#!/usr/bin/env python3
"""Exercise BIOS EBR traversal, bounds checks and VBR chainloading in QEMU."""
from __future__ import annotations

import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SECTOR = 512
DISK_SECTORS = 16384


def run(command: list[str]) -> None:
    print("+", " ".join(command))
    subprocess.run(command, cwd=ROOT, check=True)


def read_log(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def make_disk(
    stage1: bytes,
    stage2: bytes,
    vbr: bytes,
    *,
    link_mode: str = "valid",
    corrupt_vbr: bool = False,
    corrupt_second_ebr_signature: bool = False,
    invalid_ebr_entry: bool = False,
    truncate_ebr_read: bool = False,
    truncate_vbr_read: bool = False,
) -> bytearray:
    disk = bytearray(DISK_SECTORS * SECTOR)
    disk[:SECTOR] = stage1
    disk[SECTOR:SECTOR + len(stage2)] = stage2

    # Extended container, one independent primary partition, and EBR #1.
    ext = 446
    disk[ext + 4] = 0x0F
    disk[ext + 8:ext + 12] = (16).to_bytes(4, "little")
    ext_size = 600 if link_mode == "depth_limit" else 96
    disk[ext + 12:ext + 16] = ext_size.to_bytes(4, "little")

    primary = 446 + 16
    disk[primary] = 0x80
    disk[primary + 4] = 0x83
    primary_start = 2048 if link_mode == "depth_limit" else 256
    disk[primary + 8:primary + 12] = primary_start.to_bytes(4, "little")
    disk[primary + 12:primary + 16] = (1024).to_bytes(4, "little")
    disk[510:512] = b"\x55\xAA"

    if link_mode == "depth_limit":
        # Keep all data entries empty so the four-entry menu cap does not
        # mask the independent 32-record EBR traversal limit.
        for index in range(32):
            lba = 16 + index * 16
            entry = lba * SECTOR + 446
            link = entry + 16
            disk[link + 4] = 0x0F
            disk[link + 8:link + 12] = (16 * (index + 1)).to_bytes(4, "little")
            disk[link + 12:link + 16] = (80).to_bytes(4, "little")
            disk[lba * SECTOR + 510:lba * SECTOR + 512] = b"\x55\xAA"
        return disk

    ebr1_lba = 16
    ebr1 = ebr1_lba * SECTOR + 446
    disk[ebr1 + 4] = 0x83
    disk[ebr1 + 8:ebr1 + 12] = (1).to_bytes(4, "little")
    disk[ebr1 + 12:ebr1 + 16] = (8).to_bytes(4, "little")
    if invalid_ebr_entry:
        disk[ebr1 + 8:ebr1 + 12] = (0).to_bytes(4, "little")

    link1 = ebr1 + 16
    disk[link1 + 4] = 0x0F
    if link_mode == "valid":
        link_start, link_size = 16, 80
    elif link_mode == "cycle":
        # EBR #1 -> #2; the fixture later links #2 -> #3 -> #2.
        link_start, link_size = 16, 80
    elif link_mode == "out_of_bounds":
        link_start, link_size = 100, 12
    else:
        raise ValueError(f"unknown EBR link mode: {link_mode}")
    disk[link1 + 8:link1 + 12] = link_start.to_bytes(4, "little")
    disk[link1 + 12:link1 + 16] = link_size.to_bytes(4, "little")
    disk[ebr1_lba * SECTOR + 510:ebr1_lba * SECTOR + 512] = b"\x55\xAA"

    # EBR #2 is present for the forward-link and cycle scenarios.
    ebr2_lba = 32
    ebr2 = ebr2_lba * SECTOR + 446
    disk[ebr2 + 4] = 0xAF
    disk[ebr2 + 8:ebr2 + 12] = (1).to_bytes(4, "little")
    disk[ebr2 + 12:ebr2 + 16] = (10).to_bytes(4, "little")
    disk[ebr2_lba * SECTOR + 510:ebr2_lba * SECTOR + 512] = (
        b"\x00\x00" if corrupt_second_ebr_signature else b"\x55\xAA"
    )

    if link_mode == "cycle":
        # Make a genuine two-node loop: EBR #2 -> #3 -> #2.
        ebr2_link = ebr2 + 16
        disk[ebr2_link + 4] = 0x0F
        disk[ebr2_link + 8:ebr2_link + 12] = (32).to_bytes(4, "little")
        disk[ebr2_link + 12:ebr2_link + 16] = (64).to_bytes(4, "little")
        ebr3_lba = 48
        ebr3 = ebr3_lba * SECTOR + 446
        ebr3_link = ebr3 + 16
        disk[ebr3_link + 4] = 0x0F
        disk[ebr3_link + 8:ebr3_link + 12] = (16).to_bytes(4, "little")
        disk[ebr3_link + 12:ebr3_link + 16] = (80).to_bytes(4, "little")
        disk[ebr3_lba * SECTOR + 510:ebr3_lba * SECTOR + 512] = b"\x55\xAA"

    partition_vbr = bytearray(vbr)
    if corrupt_vbr:
        partition_vbr[510:512] = b"\x00\x00"
    if not truncate_vbr_read:
        disk[33 * SECTOR:34 * SECTOR] = partition_vbr
    if truncate_ebr_read:
        # EBR #1 at LBA 16 remains readable; its link to EBR #2 (LBA 32) fails.
        return disk[:32 * SECTOR]
    # Keep EBR #2 (LBA 32) readable, but put its advertised VBR (LBA 33)
    # just beyond the end of the raw disk image.
    return disk[:33 * SECTOR] if truncate_vbr_read else disk


def start_qemu(
    qemu: str,
    image: Path,
    serial: Path,
    console: Path,
    extra_disks: tuple[Path, ...] = (),
):
    serial.unlink(missing_ok=True)
    console.unlink(missing_ok=True)
    command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={image},format=raw,if=ide,index=0",
    ]
    for index, disk in enumerate(extra_disks, start=1):
        command.extend(["-drive", f"file={disk},format=raw,if=ide,index={index}"])
    command.extend([
        "-boot", "c", "-display", "none",
        "-serial", f"file:{serial}", "-monitor", "stdio",
        "-no-reboot", "-no-shutdown",
    ])
    print("+", " ".join(command))
    stream = console.open("wb")
    process = subprocess.Popen(
        command, cwd=ROOT, stdin=subprocess.PIPE,
        stdout=stream, stderr=subprocess.STDOUT, text=True,
    )
    return process, stream


def stop_qemu(process, stream) -> None:
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
    if process.stdin:
        process.stdin.close()
    stream.close()


def wait_for(process, serial: Path, marker: str, timeout: float) -> str:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and process.poll() is None:
        output = read_log(serial)
        if marker in output:
            return output
        time.sleep(0.05)
    return read_log(serial)


def send_key(process, key: str) -> None:
    if process.stdin is None:
        raise RuntimeError("QEMU monitor input is unavailable")
    process.stdin.write(f"sendkey {key}\n")
    process.stdin.flush()


def main() -> int:
    nasm = shutil.which("nasm")
    qemu = shutil.which("qemu-system-i386")
    if not nasm or not qemu:
        print("ERROR: NASM and qemu-system-i386 are required", file=sys.stderr)
        return 2

    build = ROOT / "build"
    build.mkdir(parents=True, exist_ok=True)
    stage1_path = build / "chainload-stage1.bin"
    stage2_path = build / "chainload-stage2.bin"
    vbr_path = build / "chainload-vbr.bin"
    run([nasm, "-f", "bin", str(ROOT / "boot/bios/stage1.asm"), "-o", str(stage1_path)])
    run([nasm, "-f", "bin", str(ROOT / "boot/bios/stage2.asm"), "-o", str(stage2_path)])
    run([nasm, "-f", "bin", str(ROOT / "tests/bios_chainload_vbr.asm"), "-o", str(vbr_path)])

    stage1, stage2, vbr = stage1_path.read_bytes(), stage2_path.read_bytes(), vbr_path.read_bytes()
    if len(stage1) != SECTOR or stage1[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: invalid MBR Stage 1 image")
    if len(stage2) > 16 * SECTOR:
        raise SystemExit("ERROR: Stage 2 exceeds the reserved sixteen sectors")
    if len(vbr) != SECTOR or vbr[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: invalid test partition VBR")

    scenarios = (
        ("valid-two-ebr", "valid", False, False, False, False, False),
        ("ebr-cycle", "cycle", False, False, False, False, False),
        ("ebr-out-of-bounds", "out_of_bounds", False, False, False, False, False),
        ("ebr-depth-limit", "depth_limit", False, False, False, False, False),
        ("bad-second-ebr-signature", "valid", False, True, False, False, False),
        ("invalid-ebr-entry", "valid", False, False, True, False, False),
        ("ebr-read-failure", "valid", False, False, False, True, False),
        ("bad-selected-vbr", "valid", True, False, False, False, False),
        ("selected-vbr-read-failure", "valid", False, False, False, False, True),
    )

    for name, link_mode, corrupt_vbr, corrupt_ebr2, invalid_ebr_entry, truncate_ebr_read, truncate_vbr_read in scenarios:
        image = build / f"qboot-chainload-{name}.img"
        serial = build / f"qboot-chainload-{name}.serial"
        console = build / f"qboot-chainload-{name}.qemu.log"
        image.write_bytes(make_disk(
            stage1, stage2, vbr, link_mode=link_mode,
            corrupt_vbr=corrupt_vbr,
            corrupt_second_ebr_signature=corrupt_ebr2,
            invalid_ebr_entry=invalid_ebr_entry,
            truncate_ebr_read=truncate_ebr_read,
            truncate_vbr_read=truncate_vbr_read,
        ))
        process, stream = start_qemu(qemu, image, serial, console)
        try:
            if name == "valid-two-ebr":
                output = wait_for(process, serial, "MBR partition 0x06", 8.0)
                if "MBR partition 0x06" not in output:
                    raise RuntimeError(f"{name}: second logical partition was not listed")
                send_key(process, "3")
                output = wait_for(process, serial, "QBOOT CHAINLOAD PASS", 3.0)
                if "QBOOT CHAINLOAD PASS" not in output:
                    raise RuntimeError(f"{name}: selected VBR did not execute")
                print("PASS: BIOS EBR traversal listed and chainloaded logical partition 6")

            elif name in (
                "ebr-cycle", "ebr-out-of-bounds", "bad-second-ebr-signature",
                "invalid-ebr-entry", "ebr-read-failure", "ebr-depth-limit",
            ):
                output = wait_for(process, serial, "BOOT MANAGER", 8.0)
                output = read_log(serial)
                if name == "ebr-cycle":
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-CYCLE-0003",
                        "Affected EBR LBA: 0x00000020",
                        "MBR partition 0x06",
                    )
                    forbidden = ("MBR partition 0x07",)
                elif name == "ebr-out-of-bounds":
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-LINK-0004",
                        "Affected EBR LBA: 0x00000010",
                        "EBR link target LBA: 0x00000074",
                        "MBR partition 0x05",
                    )
                    forbidden = ("MBR partition 0x06",)
                elif name == "bad-second-ebr-signature":
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-SIGNATURE-0002",
                        "Affected EBR LBA: 0x00000020",
                        "Expected EBR signature: 0xAA55",
                        "Observed EBR signature: 0x0000",
                    )
                    forbidden = ("MBR partition 0x06",)
                elif name == "invalid-ebr-entry":
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-ENTRY-0005",
                        "Affected EBR LBA: 0x00000010",
                    )
                    forbidden = ("MBR partition 0x05", "MBR partition 0x06")
                elif name == "ebr-depth-limit":
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-LIMIT-0006",
                        "Affected EBR LBA: 0x00000210",
                    )
                    forbidden = ("MBR partition 0x05", "MBR partition 0x06")
                else:
                    required = (
                        "QBOOT_ERROR=QBD-BIOS-EBR-READ-0001",
                        "Affected EBR LBA: 0x00000020",
                        "BIOS AH status: 0x",
                        "MBR partition 0x05",
                    )
                    forbidden = ("MBR partition 0x06",)
                missing = [marker for marker in required if marker not in output]
                present = [marker for marker in forbidden if marker in output]
                if missing or present:
                    raise RuntimeError(
                        f"{name}: EBR diagnostic mismatch; missing={missing}, unexpected={present}"
                    )
                if name == "ebr-read-failure":
                    status_match = re.search(r"BIOS AH status: 0x([0-9A-F]{2})", output)
                    if not status_match or int(status_match.group(1), 16) == 0:
                        raise RuntimeError(f"{name}: raw BIOS AH status was absent or zero")
                print(f"PASS: BIOS EBR {name} reports the failed stage and prevents false entries")

            elif name == "bad-selected-vbr":
                output = wait_for(process, serial, "MBR partition 0x06", 8.0)
                if "MBR partition 0x06" not in output:
                    raise RuntimeError(f"{name}: expected logical partition was not listed")
                send_key(process, "3")
                output = wait_for(
                    process, serial,
                    "QBOOT_ERROR=QBD-BIOS-CHAINLOAD-SIGNATURE-0002", 3.0,
                )
                required = (
                    "QBOOT_ERROR=QBD-BIOS-CHAINLOAD-SIGNATURE-0002",
                    "Affected BIOS drive: 0x80",
                    "Affected MBR partition: 0x06",
                    "Expected VBR signature: 0xAA55",
                    "Observed VBR signature: 0x0000",
                )
                missing = [marker for marker in required if marker not in output]
                if missing:
                    raise RuntimeError(f"{name}: invalid VBR diagnostic incomplete: {missing}")
                if "QBOOT CHAINLOAD PASS" in output:
                    raise RuntimeError(f"{name}: invalid VBR was unexpectedly executed")
                print("PASS: BIOS chainloader reports invalid VBR signature with stable code and partition context")

            elif name == "selected-vbr-read-failure":
                output = wait_for(process, serial, "MBR partition 0x06", 8.0)
                if "MBR partition 0x06" not in output:
                    raise RuntimeError(f"{name}: expected logical partition was not listed")
                send_key(process, "3")
                output = wait_for(
                    process, serial,
                    "QBOOT_ERROR=QBD-BIOS-CHAINLOAD-READ-0001", 3.0,
                )
                required = (
                    "QBOOT_ERROR=QBD-BIOS-CHAINLOAD-READ-0001",
                    "Affected BIOS drive: 0x80",
                    "Affected MBR partition: 0x06",
                    "BIOS AH status: 0x",
                )
                missing = [marker for marker in required if marker not in output]
                status_match = re.search(r"BIOS AH status: 0x([0-9A-F]{2})", output)
                status = status_match.group(1) if status_match else "absent"
                if missing or not status_match or int(status, 16) == 0:
                    raise RuntimeError(
                        f"{name}: BIOS read diagnostic incomplete; missing={missing}, status={status}"
                    )
                print("PASS: BIOS chainloader reports failed INT 13h read, raw AH status and partition context")

        except RuntimeError as exc:
            stream.flush()
            print(f"FAIL: {exc}")
            print("===== SERIAL =====")
            print(read_log(serial)[-4000:] or "<empty>")
            print("===== QEMU MONITOR/STDERR =====")
            print(read_log(console)[-4000:] or "<empty>")
            return 1
        finally:
            stop_qemu(process, stream)

    # Probe a second BIOS hard disk from a test Stage 1 that loads Stage 2
    # from 0x80 but hands 0x81 to Stage 2 for MBR discovery.
    stage1_source = (ROOT / "boot/bios/stage1.asm").read_text(encoding="utf-8")
    launch_block = "launch:\n mov dl,[boot_drive]\n jmp 0:0x8000"
    if launch_block not in stage1_source:
        raise SystemExit("ERROR: Stage 1 launch block changed; update the MBR probe fixture")
    probe_stage1_source = stage1_source.replace(
        launch_block, "launch:\n mov dl,0x81\n jmp 0:0x8000", 1
    )
    probe_asm = build / "chainload-stage1-drive81.asm"
    probe_bin = build / "chainload-stage1-drive81.bin"
    probe_asm.write_text(probe_stage1_source, encoding="utf-8")
    run([nasm, "-f", "bin", str(probe_asm), "-o", str(probe_bin)])
    probe_stage1 = probe_bin.read_bytes()
    if len(probe_stage1) != SECTOR or probe_stage1[510:512] != b"\x55\xAA":
        raise RuntimeError("invalid test Stage 1 drive-override image")

    probe_boot = build / "qboot-mbr-probe-signature.img"
    probe_serial = build / "qboot-mbr-probe-signature.serial"
    probe_console = build / "qboot-mbr-probe-signature.qemu.log"
    invalid_mbr_disk = build / "qboot-mbr-invalid-signature.img"
    probe_boot.write_bytes(make_disk(probe_stage1, stage2, vbr))
    invalid_mbr_disk.write_bytes(bytes(64 * SECTOR))
    process, stream = start_qemu(
        qemu, probe_boot, probe_serial, probe_console, (invalid_mbr_disk,)
    )
    try:
        output = wait_for(
            process, probe_serial,
            "QBOOT_ERROR=QBD-BIOS-MBR-SIGNATURE-0003", 8.0,
        )
        required = (
            "QBOOT_ERROR=QBD-BIOS-MBR-SIGNATURE-0003",
            "Affected BIOS drive: 0x81",
            "Expected MBR signature: 0xAA55",
            "Observed MBR signature: 0x0000",
        )
        missing = [marker for marker in required if marker not in output]
        if missing:
            raise RuntimeError(f"mbr-invalid-signature: diagnostic incomplete: {missing}")
        print("PASS: BIOS MBR discovery reports invalid second-disk signature and drive context")
    except RuntimeError as exc:
        stream.flush()
        print(f"FAIL: {exc}")
        print("===== SERIAL =====")
        print(read_log(probe_serial)[-4000:] or "<empty>")
        print("===== QEMU MONITOR/STDERR =====")
        print(read_log(probe_console)[-4000:] or "<empty>")
        return 1
    finally:
        stop_qemu(process, stream)

    probe_serial = build / "qboot-mbr-probe-no-drive.serial"
    probe_console = build / "qboot-mbr-probe-no-drive.qemu.log"
    process, stream = start_qemu(qemu, probe_boot, probe_serial, probe_console)
    try:
        output = wait_for(
            process, probe_serial,
            "QBOOT_ERROR=QBD-BIOS-MBR-EDD-0001", 8.0,
        )
        required = (
            "QBOOT_ERROR=QBD-BIOS-MBR-EDD-0001",
            "Affected BIOS drive: 0x81",
            "BIOS AH status: 0x",
        )
        missing = [marker for marker in required if marker not in output]
        if missing:
            raise RuntimeError(f"mbr-no-drive: diagnostic incomplete: {missing}")
        print("PASS: BIOS MBR discovery reports unavailable EDD drive before attempting a read")
    except RuntimeError as exc:
        stream.flush()
        print(f"FAIL: {exc}")
        print("===== SERIAL =====")
        print(read_log(probe_serial)[-4000:] or "<empty>")
        print("===== QEMU MONITOR/STDERR =====")
        print(read_log(probe_console)[-4000:] or "<empty>")
        return 1
    finally:
        stop_qemu(process, stream)

    print("PASS: BIOS Stage 1 loaded Stage 2 from the MBR reserved area")
    print("PASS: EBR read, signature, entry, link and cycle diagnostics were verified")
    print("PASS: malformed VBR signature and failed VBR reads were rejected before control transfer")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
