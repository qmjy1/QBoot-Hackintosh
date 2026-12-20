#!/usr/bin/env python3
"""Boot the two-stage QBoot BIOS image in QEMU and inspect serial output."""
from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--image", default="build/qboot-bios.img")
    parser.add_argument("--timeout", type=float, default=4.0)
    args = parser.parse_args()

    qemu = shutil.which(args.qemu)
    if not qemu:
        print(f"ERROR: QEMU executable not found: {args.qemu}", file=sys.stderr)
        return 2

    image = Path(args.image)
    if not image.is_absolute():
        image = ROOT / image
    if not image.is_file():
        print(f"ERROR: BIOS image not found: {image}", file=sys.stderr)
        return 2

    required = (
        b"QBOOT STAGE2",
        b"BOOT MANAGER",
        b"1-4: chainload listed primary/logical MBR partition",
    )

    for cpu in (None, "486"):
        command = [
            qemu, "-machine", "pc,accel=tcg", "-m", "32M",
            "-drive", f"file={image},format=raw,if=floppy",
            "-boot", "a", "-display", "none", "-serial", "stdio",
            "-monitor", "none", "-no-reboot", "-no-shutdown",
        ]
        if cpu:
            command[1:1] = ["-cpu", cpu]
        try:
            completed = subprocess.run(
                command, cwd=ROOT, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, timeout=args.timeout, check=False,
            )
            output = completed.stdout or b""
        except subprocess.TimeoutExpired as exc:
            output = exc.stdout or b""

        if isinstance(output, str):
            output = output.encode("utf-8", errors="replace")

        missing = [item.decode("ascii") for item in required if item not in output]
        if missing:
            print(f"FAIL: QEMU did not complete the two-stage boot (cpu={cpu or 'default'})")
            print("Missing markers: " + ", ".join(missing))
            print(output.decode("utf-8", errors="replace")[-4000:])
            return 1

        if b"E820 entries:" not in output and b"INT12 conventional memory" not in output:
            print(f"FAIL: no firmware memory-discovery result was reported (cpu={cpu or 'default'})")
            print(output.decode("utf-8", errors="replace")[-4000:])
            return 1

        if cpu == "486" and b"CPU class: 386 or newer" not in output:
            print("FAIL: 486 CPU model did not pass the guarded 386-class check")
            print(output.decode("utf-8", errors="replace")[-4000:])
            return 1

        print(f"PASS: BIOS Stage 1/Stage 2 boot and menu (cpu={cpu or 'default'})")
        print(f"PASS: firmware memory discovery (cpu={cpu or 'default'})")


    # Stage 1 itself must identify a failed Stage 2 read on an EDD hard disk.
    truncated_image = ROOT / "build" / "qboot-stage1-truncated.img"
    truncated_image.write_bytes(image.read_bytes()[:512])
    truncated_command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={truncated_image},format=raw,if=ide",
        "-boot", "c", "-display", "none", "-serial", "stdio",
        "-monitor", "none", "-no-reboot", "-no-shutdown",
    ]
    try:
        truncated_result = subprocess.run(
            truncated_command, cwd=ROOT, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=args.timeout, check=False,
        )
        truncated_output = truncated_result.stdout or b""
    except subprocess.TimeoutExpired as exc:
        truncated_output = exc.stdout or b""
    if isinstance(truncated_output, str):
        truncated_output = truncated_output.encode("utf-8", errors="replace")
    required_stage1 = (
        b"QBOOT_ERROR=QBD-BIOS-S1-EDD-READ-0002",
        b"BIOS DL=0x80",
        b"BIOS AH=0x",
    )
    missing_stage1 = [value.decode("ascii") for value in required_stage1
                      if value not in truncated_output]
    status_match = re.search(rb"BIOS AH=0x([0-9A-F]{2})", truncated_output)
    if missing_stage1 or not status_match or int(status_match.group(1), 16) == 0:
        print("FAIL: BIOS Stage 1 did not report the truncated Stage 2 read accurately")
        print("Missing markers: " + ", ".join(missing_stage1))
        print(truncated_output.decode("utf-8", errors="replace")[-3000:])
        return 1
    print("PASS: BIOS Stage 1 reports EDD Stage 2 read failure, BIOS drive and raw AH status")


    # A standard 720 KiB floppy has nine sectors per track. Stage 1's
    # sixteen-sector read from sector 2 crosses the track boundary and must fail.
    truncated_floppy = ROOT / "build" / "qboot-stage1-chs-truncated.img"
    chs_floppy = bytearray(720 * 1024)
    chs_floppy[:512] = image.read_bytes()[:512]
    truncated_floppy.write_bytes(chs_floppy)
    chs_command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={truncated_floppy},format=raw,if=floppy",
        "-boot", "a", "-display", "none", "-serial", "stdio",
        "-monitor", "none", "-no-reboot", "-no-shutdown",
    ]
    try:
        chs_result = subprocess.run(
            chs_command, cwd=ROOT, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=args.timeout, check=False,
        )
        chs_output = chs_result.stdout or b""
    except subprocess.TimeoutExpired as exc:
        chs_output = exc.stdout or b""
    if isinstance(chs_output, str):
        chs_output = chs_output.encode("utf-8", errors="replace")
    required_chs = (
        b"QBOOT_ERROR=QBD-BIOS-S1-CHS-READ-0003",
        b"BIOS DL=0x00",
        b"BIOS AH=0x",
    )
    missing_chs = [value.decode("ascii") for value in required_chs
                   if value not in chs_output]
    chs_status = re.search(rb"BIOS AH=0x([0-9A-F]{2})", chs_output)
    if missing_chs or not chs_status or int(chs_status.group(1), 16) == 0:
        print("FAIL: BIOS Stage 1 did not report the truncated floppy CHS read accurately")
        print("Missing markers: " + ", ".join(missing_chs))
        print(chs_output.decode("utf-8", errors="replace")[-3000:])
        return 1
    print("PASS: BIOS Stage 1 reports floppy CHS read failure, BIOS drive and raw AH status")

    print("PASS: guarded legacy CPU path exercised with QEMU 486 model")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
