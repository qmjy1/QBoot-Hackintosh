#!/usr/bin/env python3
"""Exercise BIOS MBR partition selection and VBR chainloading in QEMU."""
from __future__ import annotations

import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SECTOR = 512
DISK_SECTORS = 16384
PARTITION_START = 64
PARTITION_SECTORS = 8192


def run(command: list[str]) -> None:
    print("+", " ".join(command))
    subprocess.run(command, cwd=ROOT, check=True)


def read_log(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def main() -> int:
    nasm = shutil.which("nasm")
    qemu = shutil.which("qemu-system-i386")
    if not nasm or not qemu:
        print("ERROR: NASM and qemu-system-i386 are required", file=sys.stderr)
        return 2

    build = ROOT / "build"
    build.mkdir(parents=True, exist_ok=True)
    stage1 = build / "chainload-stage1.bin"
    stage2 = build / "chainload-stage2.bin"
    vbr = build / "chainload-vbr.bin"
    image = build / "qboot-chainload.img"
    serial = build / "qboot-chainload.serial"
    qemu_console = build / "qboot-chainload.qemu.log"

    run([nasm, "-f", "bin", str(ROOT / "boot/bios/stage1.asm"), "-o", str(stage1)])
    run([nasm, "-f", "bin", str(ROOT / "boot/bios/stage2.asm"), "-o", str(stage2)])
    run([nasm, "-f", "bin", str(ROOT / "tests/bios_chainload_vbr.asm"), "-o", str(vbr)])

    first = stage1.read_bytes()
    second = stage2.read_bytes()
    partition_vbr = vbr.read_bytes()
    if len(first) != SECTOR or first[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: invalid MBR Stage 1 image")
    if len(second) > 8 * SECTOR:
        raise SystemExit("ERROR: Stage 2 exceeds the reserved eight sectors")
    if len(partition_vbr) != SECTOR or partition_vbr[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: invalid test partition VBR")

    disk = bytearray(DISK_SECTORS * SECTOR)
    disk[:SECTOR] = first
    disk[SECTOR:SECTOR + len(second)] = second

    # Extended container, an independent primary partition, and two EBRs.
    # The test selects logical partition 6 to verify traversal beyond the first EBR.
    ext_entry = 446
    disk[ext_entry] = 0x00
    disk[ext_entry + 4] = 0x0F
    disk[ext_entry + 8:ext_entry + 12] = (16).to_bytes(4, "little")
    disk[ext_entry + 12:ext_entry + 16] = (96).to_bytes(4, "little")

    primary_entry = 446 + 16
    disk[primary_entry] = 0x80
    disk[primary_entry + 1:primary_entry + 4] = bytes((0x01, 0x01, 0x00))
    disk[primary_entry + 4] = 0x83
    disk[primary_entry + 5:primary_entry + 8] = bytes((0xFE, 0xFF, 0xFF))
    disk[primary_entry + 8:primary_entry + 12] = (256).to_bytes(4, "little")
    disk[primary_entry + 12:primary_entry + 16] = (1024).to_bytes(4, "little")
    disk[510:512] = b"\\x55\\xAA"

    ebr1_offset = 16 * SECTOR
    ebr1 = ebr1_offset + 446
    disk[ebr1 + 4] = 0x83
    disk[ebr1 + 8:ebr1 + 12] = (1).to_bytes(4, "little")
    disk[ebr1 + 12:ebr1 + 16] = (8).to_bytes(4, "little")
    link1 = ebr1 + 16
    disk[link1 + 4] = 0x0F
    disk[link1 + 8:link1 + 12] = (16).to_bytes(4, "little")
    disk[link1 + 12:link1 + 16] = (80).to_bytes(4, "little")
    disk[ebr1_offset + 510:ebr1_offset + 512] = b"\\x55\\xAA"

    ebr2_offset = 32 * SECTOR
    ebr2 = ebr2_offset + 446
    disk[ebr2 + 4] = 0xAF
    disk[ebr2 + 8:ebr2 + 12] = (1).to_bytes(4, "little")
    disk[ebr2 + 12:ebr2 + 16] = (10).to_bytes(4, "little")
    disk[ebr2_offset + 510:ebr2_offset + 512] = b"\\x55\\xAA"

    vbr_offset = 33 * SECTOR
    disk[vbr_offset:vbr_offset + SECTOR] = partition_vbr
    image.write_bytes(disk)
    serial.unlink(missing_ok=True)
    qemu_console.unlink(missing_ok=True)

    command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={image},format=raw,if=ide",
        "-boot", "c", "-display", "none",
        "-serial", f"file:{serial}", "-monitor", "stdio",
        "-no-reboot", "-no-shutdown",
    ]
    console_stream = qemu_console.open("wb")
    process = subprocess.Popen(
        command, cwd=ROOT, stdin=subprocess.PIPE,
        stdout=console_stream, stderr=subprocess.STDOUT, text=True,
    )
    try:
        deadline = time.monotonic() + 10.0
        key_sent = False
        while time.monotonic() < deadline and process.poll() is None:
            output = read_log(serial)
            if ("BOOT MANAGER" in output and
                    "MBR partition 0x05" in output and
                    "MBR partition 0x06" in output):
                if not key_sent:
                    assert process.stdin is not None
                    process.stdin.write("sendkey 3\n")
                    process.stdin.flush()
                    key_sent = True
            if "QBOOT CHAINLOAD PASS" in output:
                print("PASS: BIOS Stage 1 loaded Stage 2 from the MBR reserved area")
                print("PASS: Stage 2 enumerated an independent primary MBR partition")
                print("PASS: Stage 2 followed two EBR records and listed logical partitions 5 and 6")
                print("PASS: selected second logical partition VBR was validated and chainloaded")
                return 0
            time.sleep(0.05)

        console_stream.flush()
        print("FAIL: BIOS EBR logical-partition chainload test did not reach the VBR marker")
        print(f"QEMU exit status: {process.poll()}")
        print("===== SERIAL =====")
        print(read_log(serial)[-4000:] or "<empty>")
        print("===== QEMU MONITOR/STDERR =====")
        print(read_log(qemu_console)[-4000:] or "<empty>")
        return 1
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        if process.stdin:
            process.stdin.close()
        console_stream.close()


if __name__ == "__main__":
    raise SystemExit(main())
