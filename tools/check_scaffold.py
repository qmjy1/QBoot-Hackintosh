#!/usr/bin/env python3
"""Validate required QBoot source, test, documentation and build files."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
REQUIRED = (
    "README.md",
    "CONTRIBUTING.md",
    "Makefile",
    "docs/ROADMAP.md",
    "docs/ARCHITECTURE.md",
    "docs/COMPATIBILITY.md",
    "docs/UI-DESIGN.md",
    "boot/bios/stage1.asm",
    "boot/bios/stage2.asm",
    "boot/uefi/main.c",
    "core/hfsplus.h",
    "core/hfsplus.c",
    "core/memory.c",
    "core/partition.h",
    "core/partition.c",
    "include/string.h",
    "core/partition.h",
    "core/partition.c",
    "tests/test_hfsplus.c",
    "tests/test_partition.c",
    "tests/test_partition.c",
    "tools/build_bios.py",
    "tools/test_bios_qemu.py",
    "tools/build_uefi.py",
    "tools/test_core.py",
)
missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
if missing:
    print("FAIL: missing required QBoot files:")
    for name in missing:
        print(f"  - {name}")
    sys.exit(1)
print(f"PASS: {len(REQUIRED)} required project files present")
