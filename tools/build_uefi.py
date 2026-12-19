#!/usr/bin/env python3
"""Build freestanding UEFI IA32 and x86_64 boot applications."""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "boot" / "uefi" / "main.c"


def run(command: list[str]) -> None:
    print("+", " ".join(command))
    subprocess.run(command, cwd=ROOT, check=True)


def main() -> int:
    clang = shutil.which("clang")
    linker = shutil.which("lld-link")
    if not clang or not linker:
        print("ERROR: clang and lld-link are required for UEFI builds", file=sys.stderr)
        return 2

    targets = (
        ("x86_64", "x86_64-pc-windows-msvc", "x64", "efi_main"),
        ("ia32", "i686-pc-windows-msvc", "x86", "_efi_main"),
    )
    for name, target, machine, entry in targets:
        out_dir = ROOT / "build" / "uefi" / name
        out_dir.mkdir(parents=True, exist_ok=True)
        obj = out_dir / "main.obj"
        image = out_dir / ("BOOTX64.EFI" if name == "x86_64" else "BOOTIA32.EFI")
        run([
            clang, "-target", target, "-std=c11", "-O2",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fshort-wchar", "-Wall", "-Wextra", "-Werror",
            "-c", str(SOURCE), "-o", str(obj),
        ])
        run([
            linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
            f"/machine:{machine}", f"/entry:{entry}", "/opt:ref",
            f"/out:{image}", str(obj),
        ])
        data = image.read_bytes()
        if len(data) < 512 or data[:2] != b"MZ":
            raise SystemExit(f"ERROR: {image} is not a valid PE image")
        pe_offset = int.from_bytes(data[0x3C:0x40], "little")
        if data[pe_offset:pe_offset + 4] != b"PE\0\0":
            raise SystemExit(f"ERROR: {image} has no PE signature")
        print(f"PASS: {name} UEFI application ({len(data)} bytes): {image.relative_to(ROOT)}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
