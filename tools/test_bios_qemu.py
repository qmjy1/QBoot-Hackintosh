#!/usr/bin/env python3
"""Boot the two-stage QBoot BIOS image in QEMU and inspect serial output."""
from __future__ import annotations

import argparse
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

    command = [
        qemu, "-machine", "pc,accel=tcg", "-m", "32M",
        "-drive", f"file={image},format=raw,if=floppy",
        "-boot", "a", "-display", "none", "-serial", "stdio",
        "-monitor", "none", "-no-reboot", "-no-shutdown",
    ]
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

    required = (
        b"QBOOT STAGE1: loading stage2",
        b"QBOOT STAGE2",
        b"BOOT MANAGER",
        b"1-4: chainload listed MBR primary partition",
    )
    missing = [item.decode("ascii") for item in required if item not in output]
    if missing:
        print("FAIL: QEMU did not complete the two-stage boot")
        print("Missing markers: " + ", ".join(missing))
        print(output.decode("utf-8", errors="replace")[-4000:])
        return 1

    if b"E820 entries:" not in output and b"INT12 conventional memory" not in output:
        print("FAIL: no firmware memory-discovery result was reported")
        print(output.decode("utf-8", errors="replace")[-4000:])
        return 1

    print("PASS: BIOS stage 1 loaded and entered stage 2")
    print("PASS: real-mode boot menu reached")
    print("PASS: firmware memory discovery reported a result")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
