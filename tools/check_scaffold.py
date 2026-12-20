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
    "core/hfsplus_unicode.h",
    "core/hfsplus_unicode.c",
    "core/hfsplus_unicode_tables.h",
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
    "tools/gen_hfsplus_unicode.py",
    "data/hfsplus/UnicodeData-3.2.0.trimmed.txt",
    "data/hfsplus/tn1150_lower_case.txt",
    "docs/HFSPLUS-UNICODE.md",
)
missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
if missing:
    print("FAIL: missing required QBoot files:")
    for name in missing:
        print(f"  - {name}")
    sys.exit(1)
stage1_source = (ROOT / "boot/bios/stage1.asm").read_text(encoding="utf-8")
stage1_code = stage1_source.split("boot_drive db", 1)[0].lower()
stage1_code = re.sub(r";[^\n]*", "", stage1_code)
forbidden_8086 = (
    r"\b(?:eax|ebx|ecx|edx|esi|edi|ebp|esp|eip)\b",
    r"\b(?:movzx|movsx|pushad|popad|pushfd|popfd|cpuid|invlpg|rdmsr|wrmsr)\b",
    r"\b(?:bits|use)\s+32\b",
    r"\b(?:o32|a32)\b",
)
violations = [pattern for pattern in forbidden_8086 if re.search(pattern, stage1_code)]
if violations:
    print("FAIL: BIOS Stage 1 contains instructions or registers outside the 8086 subset")
    for pattern in violations:
        print(f"  - matched {pattern}")
    sys.exit(1)
print("PASS: BIOS Stage 1 source stays within the 8086-compatible register/instruction subset")

stage2_source = (ROOT / "boot/bios/stage2.asm").read_text(encoding="utf-8").lower()
stage2_startup_raw = stage2_source.split("wait_key:", 1)[0]
detect_cpu_full_raw = stage2_source.split("detect_cpu:", 1)[1].split("collect_memory:", 1)[0]
detect_cpu_prefix_raw = detect_cpu_full_raw.split("; eflags.id must toggle", 1)[0]
pre386_body_raw = detect_cpu_full_raw.split(".pre386:", 1)[1]
collect_memory_raw = stage2_source.split("collect_memory:", 1)[1].split("scan_disk:", 1)[0]
scan_disk_full_raw = stage2_source.split("scan_disk:", 1)[1].split("scan_ebr_chain:", 1)[0]
scan_disk_raw = scan_disk_full_raw.split(".done:", 1)[0]
scan_disk_done_raw = scan_disk_full_raw.split(".done:", 1)[1]
menu_input_raw = stage2_source.split("wait_key:", 1)[1].split("select_partition:", 1)[0]
strip_asm_comments = lambda text: re.sub(r";[^\n]*", "", text)
stage2_startup = strip_asm_comments(stage2_startup_raw)
detect_cpu_full = strip_asm_comments(detect_cpu_full_raw)
detect_cpu_prefix = strip_asm_comments(detect_cpu_prefix_raw)
pre386_body = strip_asm_comments(pre386_body_raw)
collect_memory = strip_asm_comments(collect_memory_raw)
scan_disk = strip_asm_comments(scan_disk_raw)
scan_disk_done = strip_asm_comments(scan_disk_done_raw)
menu_input = strip_asm_comments(menu_input_raw)
post386_pattern = r"\b(?:eax|ebx|ecx|edx|esi|edi|ebp|esp|eip)\b|\b(?:movzx|movsx|pushad|popad|pushfd|popfd|cpuid|invlpg|rdmsr|wrmsr)\b"

def guarded_before_post386(section: str, gate_pattern: str) -> bool:
    gate = re.search(gate_pattern, section)
    first_post386 = re.search(post386_pattern, section)
    return gate is not None and (
        first_post386 is None or gate.end() < first_post386.start()
    )

branch_pos = detect_cpu_full.find("jne .pre386")
pushfd_pos = detect_cpu_full.find("pushfd")
if branch_pos < 0 or pushfd_pos < 0 or branch_pos > pushfd_pos:
    print("FAIL: Stage 2 must branch to the pre-386 path before EFLAGS/CPUID instructions")
    sys.exit(1)
if (re.search(post386_pattern, stage2_startup) or
        re.search(post386_pattern, detect_cpu_prefix) or
        re.search(post386_pattern, menu_input)):
    print("FAIL: Stage 2 startup, pre-386 detection or menu path contains a post-386 instruction")
    sys.exit(1)
if not guarded_before_post386(
        collect_memory, r"cmp byte \[cpu_386_flag\], 1\s+jne \.fallback"):
    print("FAIL: Stage 2 must gate E820/32-bit memory-map code behind the 386 check")
    sys.exit(1)
if re.search(post386_pattern, collect_memory.split(".fallback:", 1)[1]):
    print("FAIL: Stage 2 INT 12h fallback path contains a post-386 instruction")
    sys.exit(1)
if not guarded_before_post386(
        scan_disk, r"cmp byte \[cpu_386_flag\], 1\s+jne \.done"):
    print("FAIL: Stage 2 must gate MBR/EDD scanning behind the 386 check")
    sys.exit(1)
if (re.search(post386_pattern, collect_memory.split(".fallback:", 1)[1]) or
        re.search(post386_pattern, pre386_body) or
        re.search(post386_pattern, scan_disk_done)):
    print("FAIL: Stage 2 pre-386 fallback/return path contains a post-386 instruction")
    sys.exit(1)
print("PASS: Stage 2 pre-386 menu/INT 12h paths are guarded from 386+ instructions")

print(f"PASS: {len(REQUIRED)} required project files present")
