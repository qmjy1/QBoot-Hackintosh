#!/usr/bin/env python3
"""Validate the required QBoot project and first BIOS prototype files."""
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
    "tools/build_bios.py",
    "tools/test_bios_qemu.py",
)
missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
if missing:
    print("FAIL: missing required project files:")
    for name in missing:
        print(f"  - {name}")
    sys.exit(1)
print(f"PASS: {len(REQUIRED)} required project files present")
