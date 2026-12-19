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
        ("x86_64", "x86_64-pc-windows-msvc", "x64", "efi_main", 0x8664),
        ("ia32", "i686-pc-windows-msvc", "x86", "efi_main", 0x014C),
    )
    sources = (
        (SOURCE, "main.obj"),
        (ROOT / "core" / "hfsplus.c", "hfsplus.obj"),
        (ROOT / "core" / "partition.c", "partition.obj"),
        (ROOT / "core" / "memory.c", "memory.obj"),
    )

    for name, target, machine, entry, expected_machine in targets:
        out_dir = ROOT / "build" / "uefi" / name
        out_dir.mkdir(parents=True, exist_ok=True)
        image = out_dir / ("BOOTX64.EFI" if name == "x86_64" else "BOOTIA32.EFI")
        objects: list[str] = []

        for source, object_name in sources:
            obj = out_dir / object_name
            run([
                clang, "-target", target, "-std=c11", "-O2",
                "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
                "-fshort-wchar", "-Wall", "-Wextra", "-Werror",
                "-I", str(ROOT / "include"),
                "-c", str(source), "-o", str(obj),
            ])
            objects.append(str(obj))

        run([
            linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
            f"/machine:{machine}", f"/entry:{entry}", "/opt:ref",
            f"/out:{image}", *objects,
        ])

        data = image.read_bytes()
        if len(data) < 512 or data[:2] != b"MZ":
            raise SystemExit(f"ERROR: {image} is not a valid PE image")
        pe_offset = int.from_bytes(data[0x3C:0x40], "little")
        if data[pe_offset:pe_offset + 4] != b"PE\0\0":
            raise SystemExit(f"ERROR: {image} has no PE signature")

        machine_value = int.from_bytes(data[pe_offset + 4:pe_offset + 6], "little")
        optional_header = pe_offset + 24
        subsystem = int.from_bytes(data[optional_header + 68:optional_header + 70], "little")
        expected_magic = 0x20B if name == "x86_64" else 0x10B
        optional_magic = int.from_bytes(data[optional_header:optional_header + 2], "little")
        if machine_value != expected_machine:
            raise SystemExit(
                f"ERROR: {image} has unexpected PE machine 0x{machine_value:04X}"
            )
        if optional_magic != expected_magic or subsystem != 10:
            raise SystemExit(
                f"ERROR: {image} has invalid EFI PE optional header "
                f"(magic=0x{optional_magic:04X}, subsystem={subsystem})"
            )
        print(
            f"PASS: {name} EFI application, PE machine 0x{machine_value:04X}, "
            f"{len(data)} bytes: {image.relative_to(ROOT)}"
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
