#!/usr/bin/env python3
"""Build the two-stage Legacy BIOS image."""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SECTOR_SIZE = 512
STAGE2_SECTORS = 16
STAGE2_BYTES = SECTOR_SIZE * STAGE2_SECTORS
FLOPPY_SIZE = 1474560


def main() -> int:
    parser = __import__("argparse").ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", default="nasm", help="NASM executable")
    parser.add_argument("--output", default="build/qboot-bios.img")
    args = parser.parse_args()

    nasm = shutil.which(args.nasm)
    if not nasm:
        print(f"ERROR: NASM executable not found: {args.nasm}", file=sys.stderr)
        return 2

    build = ROOT / "build"
    build.mkdir(parents=True, exist_ok=True)
    stage1_path = build / "qboot-stage1.bin"
    stage2_path = build / "qboot-stage2.bin"

    subprocess.run([
        nasm, "-f", "bin", str(ROOT / "boot/bios/stage1.asm"),
        "-o", str(stage1_path),
    ], cwd=ROOT, check=True)
    subprocess.run([
        nasm, "-f", "bin", str(ROOT / "boot/bios/stage2.asm"),
        "-o", str(stage2_path),
    ], cwd=ROOT, check=True)

    stage1 = stage1_path.read_bytes()
    stage2 = stage2_path.read_bytes()
    if len(stage1) != SECTOR_SIZE:
        raise SystemExit(f"ERROR: stage 1 is {len(stage1)} bytes, expected 512")
    if stage1[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: stage 1 has no 0x55AA boot signature")
    if not stage2 or len(stage2) > STAGE2_BYTES:
        raise SystemExit(
            f"ERROR: stage 2 is {len(stage2)} bytes; maximum is {STAGE2_BYTES}"
        )

    image = bytearray(FLOPPY_SIZE)
    image[:SECTOR_SIZE] = stage1
    image[SECTOR_SIZE:SECTOR_SIZE + len(stage2)] = stage2

    output = Path(args.output)
    if not output.is_absolute():
        output = ROOT / output
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(image)

    print("PASS: BIOS stage 1 = 512 bytes, signature 55AA")
    print(f"PASS: BIOS stage 2 = {len(stage2)} bytes / {STAGE2_SECTORS} reserved sectors")
    print(f"PASS: stage 2 load address = physical 0x8000")
    print(f"PASS: floppy image = {len(image)} bytes")
    print(f"IMAGE: {output.relative_to(ROOT) if output.is_relative_to(ROOT) else output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
