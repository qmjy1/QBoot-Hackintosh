#!/usr/bin/env python3
"""Validate required QBoot source, test, documentation and build files."""
from pathlib import Path
import re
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
    "docs/PHASE2-BOOT-MATRIX.md",
    "boot/bios/stage1.asm",
    "boot/bios/stage2.asm",
    "boot/uefi/main.c",
    "core/hfsplus.h",
    "core/hfsplus.c",
    "core/memory.c",
    "core/partition.h",
    "core/partition.c",
    "core/pe.h",
    "core/pe.c",
    "include/string.h",
    "tests/test_hfsplus.c",
    "tests/test_partition.c",
    "tests/test_pe.c",
    "tests/bios_chainload_vbr.asm",
    "tools/build_bios.py",
    "tools/test_bios_qemu.py",
    "tools/test_bios_chainload.py",
    "tools/build_uefi.py",
    "tools/test_uefi_qemu.py",
    "tools/test_uefi_ia32_qemu.py",
    "tools/test_core.py",
)
missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
if missing:
    print("FAIL: missing required QBoot files:")
    for name in missing:
        print(f"  - {name}")
    sys.exit(1)
stage1_source = (ROOT / "boot/bios/stage1.asm").read_text(encoding="utf-8")
stage1_code = stage1_source.split("boot_drive db", 1)[0].lower()
stage1_code = re.sub(r";[^\\n]*", "", stage1_code)
forbidden_8086 = (
    r"\\b(?:eax|ebx|ecx|edx|esi|edi|ebp|esp|eip)\\b",
    r"\\b(?:movzx|movsx|pushad|popad|pushfd|popfd|cpuid|invlpg|rdmsr|wrmsr)\\b",
    r"\\b(?:bits|use)\\s+32\\b",
    r"\\b(?:o32|a32)\\b",
)
violations = [pattern for pattern in forbidden_8086 if re.search(pattern, stage1_code)]
if violations:
    print("FAIL: BIOS Stage 1 contains instructions or registers outside the 8086 subset")
    for pattern in violations:
        print(f"  - matched {pattern}")
    sys.exit(1)
print("PASS: BIOS Stage 1 source stays within the 8086-compatible register/instruction subset")
print(f"PASS: {len(REQUIRED)} required project files present")
