#!/usr/bin/env python3
"""Assemble the 16-bit BIOS boot sector and wrap it in a floppy image."""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SECTOR_SIZE = 512
FLOPPY_SIZE = 1474560  # 1.44 MiB, 80 tracks * 2 heads * 18 sectors * 512 bytes


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", default="nasm", help="NASM executable")
    parser.add_argument(
        "--output", default="build/qboot-bios.img",
        help="output image path (relative to repository root unless absolute)",
    )
    args = parser.parse_args()

    nasm = shutil.which(args.nasm)
    if not nasm:
        print(f"ERROR: NASM executable not found: {args.nasm}", file=sys.stderr)
        return 2

    build_dir = ROOT / "build"
    build_dir.mkdir(parents=True, exist_ok=True)
    sector_path = build_dir / "qboot-bios-sector.bin"
    source_path = ROOT / "boot" / "bios" / "stage1.asm"

    subprocess.run(
        [nasm, "-f", "bin", str(source_path), "-o", str(sector_path)],
        cwd=ROOT,
        check=True,
    )
    sector = sector_path.read_bytes()
    if len(sector) != SECTOR_SIZE:
        raise SystemExit(f"ERROR: boot sector is {len(sector)} bytes, expected 512")
    if sector[510:512] != b"\x55\xAA":
        raise SystemExit("ERROR: missing 0x55AA BIOS boot signature")

    output = Path(args.output)
    if not output.is_absolute():
        output = ROOT / output
    output.parent.mkdir(parents=True, exist_ok=True)
    image = bytearray(FLOPPY_SIZE)
    image[:SECTOR_SIZE] = sector
    output.write_bytes(image)

    print(f"PASS: assembled {source_path.relative_to(ROOT)}")
    print(f"PASS: boot sector size = {len(sector)} bytes")
    print(f"PASS: boot signature = {sector[510:512].hex().upper()}")
    print(f"PASS: floppy image size = {len(image)} bytes")
    print(f"IMAGE: {output.relative_to(ROOT) if output.is_relative_to(ROOT) else output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
