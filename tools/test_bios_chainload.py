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
    truncate_vbr_read: bool = False,
) -> bytearray:
    disk = bytearray(DISK_SECTORS * SECTOR)
    disk[:SECTOR] = stage1
    disk[SECTOR:SECTOR + len(stage2)] = stage2

    # Extended container, one independent primary partition, and EBR #1.
    ext = 446
    disk[ext + 4] = 0x0F
    disk[ext + 8:ext + 12] = (16).to_bytes(4, "little")
    disk[ext + 12:ext + 16] = (96).to_bytes(4, "little")

    primary = 446 + 16
    disk[primary] = 0x80
    disk[primary + 4] = 0x83
    disk[primary + 8:primary + 12] = (256).to_bytes(4, "little")
    disk[primary + 12:primary + 16] = (1024).to_bytes(4, "little")
    disk[510:512] = b"\x55\xAA"

    ebr1_lba = 16
    ebr1 = ebr1_lba * SECTOR + 446
    disk[ebr1 + 4] = 0x83
    disk[ebr1 + 8:ebr1 + 12] = (1).to_bytes(4, "little")
    disk[ebr1 + 12:ebr1 + 16] = (8).to_bytes(4, "little")

    link1 = ebr1 + 16
    disk[link1 + 4] = 0x0F
    if link_mode == "valid":
        link_start, link_size = 16, 80
    elif link_mode == "cycle":
        link_start, link_size = 0, 96
    elif link_mode == "out_of_bounds":
        link_start, link_size = 100, 12
    else:
        raise ValueError(f"unknown EBR link mode: {link_mode}")
    disk[link1 + 8:link1 + 12] = link_start.to_bytes(4, "little")
    disk[link1 + 12:link1 + 16] = link_size.to_bytes(4, "little")
    disk[ebr1_lba * SECTOR + 510:ebr1_lba * SECTOR + 512] = b"\x55\xAA"

    # EBR #2 is present only for the valid forward-link scenario.
    ebr2_lba = 32
    ebr2 = ebr2_lba * SECTOR + 446
    disk[ebr2 + 4] = 0xAF
    disk[ebr2 + 8:ebr2 + 12] = (1).to_bytes(4, "little")
    disk[ebr2 + 12:ebr2 + 16] = (10).to_bytes(4, "little")
    disk[ebr2_lba * SECTOR + 510:ebr2_lba * SECTOR + 512] = (
        b"\x00\x00" if corrupt_second_ebr_signature else b"\x55\xAA"
    )

    partition_vbr = bytearray(vbr)
    if corrupt_vbr:
        partition_vbr[510:512] = b"\x00\x00"
    if not truncate_vbr_read:
        disk[33 * SECTOR:34 * SECTOR] = partition_vbr
    # Keep EBR #2 (LBA 32) readable, but put its advertised VBR (LBA 33)
    # just beyond the end of the raw disk image.
    return disk[:33 * SECTOR] if truncate_vbr_read else disk


def start_qemu(qemu: str, image: Path, serial: Path, console: Path):
    serial.unlink(missing_ok=True)
    console.unlink(missing_ok=True)
    command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={image},format=raw,if=ide",
        "-boot", "c", "-display", "none",
        "-serial", f"file:{serial}", "-monitor", "stdio",
        "-no-reboot", "-no-shutdown",
    ]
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
    if len(stage2) > 8 * SECTOR:
        raise SystemExit("ERROR: Stage 2 exceeds the reserved eight sectors")
    if len(vbr) != SECTOR or vbr[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: invalid test partition VBR")

    scenarios = (
        ("valid-two-ebr", "valid", False, False, False),
        ("ebr-cycle", "cycle", False, False, False),
        ("ebr-out-of-bounds", "out_of_bounds", False, False, False),
        ("bad-second-ebr-signature", "valid", False, True, False),
        ("bad-selected-vbr", "valid", True, False, False),
        ("selected-vbr-read-failure", "valid", False, False, True),
    )

    for name, link_mode, corrupt_vbr, corrupt_ebr2, truncate_vbr_read in scenarios:
        image = build / f"qboot-chainload-{name}.img"
        serial = build / f"qboot-chainload-{name}.serial"
        console = build / f"qboot-chainload-{name}.qemu.log"
        image.write_bytes(make_disk(
            stage1, stage2, vbr, link_mode=link_mode,
            corrupt_vbr=corrupt_vbr,
            corrupt_second_ebr_signature=corrupt_ebr2,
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

            elif name in ("ebr-cycle", "ebr-out-of-bounds", "bad-second-ebr-signature"):
                output = wait_for(process, serial, "MBR partition 0x05", 8.0)
                time.sleep(0.2)
                output = read_log(serial)
                if "MBR partition 0x06" in output:
                    raise RuntimeError(f"{name}: invalid EBR chain exposed a second logical partition")
                print(f"PASS: BIOS EBR {name} stopped safely without exposing a false partition")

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

    print("PASS: BIOS Stage 1 loaded Stage 2 from the MBR reserved area")
    print("PASS: EBR cycle, out-of-container link and invalid EBR signature were bounded")
    print("PASS: malformed VBR was rejected before control transfer")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
