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
        (ROOT / "core" / "hfsplus_unicode.c", "hfsplus_unicode.obj"),
        (ROOT / "core" / "partition.c", "partition.obj"),
        (ROOT / "core" / "memory.c", "memory.obj"),
        (ROOT / "core" / "pe.c", "pe.obj"),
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

    # Build a tiny child EFI application. The parent will load its in-memory
    # bytes while supplying the matching on-disk Device Path, then StartImage it.
    test_dir = ROOT / "build" / "uefi" / "qemu-test"
    test_dir.mkdir(parents=True, exist_ok=True)
    child_source = ROOT / "boot" / "uefi" / "child_test.c"
    child_obj = test_dir / "child_test.obj"
    child_image = test_dir / "QBOOT-TEST-CHILD.EFI"
    run([
        clang, "-target", "x86_64-pc-windows-msvc", "-std=c11", "-O2",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-Wall", "-Wextra", "-Werror", "-c",
        str(child_source), "-o", str(child_obj),
    ])
    run([
        linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
        "/machine:x64", "/entry:efi_main", "/opt:ref",
        f"/out:{child_image}", str(child_obj),
    ])
    child_data = child_image.read_bytes()
    if len(child_data) < 512 or child_data[:2] != b"MZ":
        raise SystemExit(f"ERROR: {child_image} is not a valid PE image")
    child_pe = int.from_bytes(child_data[0x3C:0x40], "little")
    if child_data[child_pe:child_pe + 4] != b"PE\0\0":
        raise SystemExit(f"ERROR: {child_image} has no PE signature")
    child_header = [
        "#ifndef QBOOT_TEST_CHILD_IMAGE_H",
        "#define QBOOT_TEST_CHILD_IMAGE_H",
        "static const unsigned char QBOOT_TEST_CHILD_IMAGE[] = {",
    ]
    for offset in range(0, len(child_data), 16):
        child_header.append("    " + ", ".join(
            f"0x{byte:02X}" for byte in child_data[offset:offset + 16]
        ) + ",")
    child_header.extend([
        "};",
        "#define QBOOT_TEST_CHILD_IMAGE_SIZE (sizeof(QBOOT_TEST_CHILD_IMAGE))",
        "#endif",
        "",
    ])
    (test_dir / "qboot_test_child_image.h").write_text(
        "\n".join(child_header), encoding="utf-8"
    )

    # Build a separate test-only x86_64 image; the production EFI images are unchanged.
    test_objects: list[str] = []
    for source, object_name in sources:
        obj = test_dir / object_name
        run([
            clang, "-target", "x86_64-pc-windows-msvc", "-std=c11", "-O2",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fshort-wchar", "-Wall", "-Wextra", "-Werror",
            "-DQBOOT_UEFI_QEMU_TEST=1",
            "-I", str(ROOT / "include"), "-I", str(test_dir),
            "-c", str(source), "-o", str(obj),
        ])
        test_objects.append(str(obj))

    test_image = test_dir / "BOOTX64.EFI"
    run([
        linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
        "/machine:x64", "/entry:efi_main", "/opt:ref",
        f"/out:{test_image}", *test_objects,
    ])
    test_data = test_image.read_bytes()
    if len(test_data) < 512 or test_data[:2] != b"MZ":
        raise SystemExit(f"ERROR: {test_image} is not a valid PE image")
    test_pe = int.from_bytes(test_data[0x3C:0x40], "little")
    if test_data[test_pe:test_pe + 4] != b"PE\0\0":
        raise SystemExit(f"ERROR: {test_image} has no PE signature")
    if int.from_bytes(test_data[test_pe + 4:test_pe + 6], "little") != 0x8664:
        raise SystemExit(f"ERROR: {test_image} is not x86_64")
    if int.from_bytes(test_data[test_pe + 24 + 68:test_pe + 24 + 70], "little") != 10:
        raise SystemExit(f"ERROR: {test_image} is not EFI_APPLICATION")
    print(f"PASS: OVMF test EFI application ({len(test_data)} bytes): {test_image.relative_to(ROOT)}")

    # Build an independent IA32 test parent and child image for 32-bit OVMF.
    ia32_test_dir = ROOT / "build" / "uefi" / "qemu-test-ia32"
    ia32_test_dir.mkdir(parents=True, exist_ok=True)
    ia32_child_obj = ia32_test_dir / "child_test.obj"
    ia32_child_image = ia32_test_dir / "QBOOT-TEST-CHILD.EFI"
    run([
        clang, "-target", "i686-pc-windows-msvc", "-std=c11", "-O2",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-Wall", "-Wextra", "-Werror", "-c",
        str(child_source), "-o", str(ia32_child_obj),
    ])
    run([
        linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
        "/machine:x86", "/entry:efi_main", "/opt:ref",
        f"/out:{ia32_child_image}", str(ia32_child_obj),
    ])
    ia32_child_data = ia32_child_image.read_bytes()
    if len(ia32_child_data) < 512 or ia32_child_data[:2] != b"MZ":
        raise SystemExit(f"ERROR: {ia32_child_image} is not a valid PE image")
    ia32_child_pe = int.from_bytes(ia32_child_data[0x3C:0x40], "little")
    if (ia32_child_data[ia32_child_pe:ia32_child_pe + 4] != b"PE\0\0" or
            int.from_bytes(ia32_child_data[ia32_child_pe + 4:ia32_child_pe + 6], "little") != 0x014C):
        raise SystemExit(f"ERROR: {ia32_child_image} is not an IA32 PE image")
    ia32_child_header = [
        "#ifndef QBOOT_TEST_CHILD_IMAGE_H",
        "#define QBOOT_TEST_CHILD_IMAGE_H",
        "static const unsigned char QBOOT_TEST_CHILD_IMAGE[] = {",
    ]
    for offset in range(0, len(ia32_child_data), 16):
        ia32_child_header.append("    " + ", ".join(
            f"0x{byte:02X}" for byte in ia32_child_data[offset:offset + 16]
        ) + ",")
    ia32_child_header.extend([
        "};",
        "#define QBOOT_TEST_CHILD_IMAGE_SIZE (sizeof(QBOOT_TEST_CHILD_IMAGE))",
        "#endif",
        "",
    ])
    (ia32_test_dir / "qboot_test_child_image.h").write_text(
        "\n".join(ia32_child_header), encoding="utf-8"
    )

    ia32_test_objects: list[str] = []
    for source, object_name in sources:
        obj = ia32_test_dir / object_name
        run([
            clang, "-target", "i686-pc-windows-msvc", "-std=c11", "-O2",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fshort-wchar", "-Wall", "-Wextra", "-Werror",
            "-DQBOOT_UEFI_QEMU_TEST=1",
            "-I", str(ROOT / "include"), "-I", str(ia32_test_dir),
            "-c", str(source), "-o", str(obj),
        ])
        ia32_test_objects.append(str(obj))

    ia32_test_image = ia32_test_dir / "BOOTIA32.EFI"
    run([
        linker, "/nologo", "/nodefaultlib", "/subsystem:efi_application",
        "/machine:x86", "/entry:efi_main", "/opt:ref",
        f"/out:{ia32_test_image}", *ia32_test_objects,
    ])
    ia32_test_data = ia32_test_image.read_bytes()
    if len(ia32_test_data) < 512 or ia32_test_data[:2] != b"MZ":
        raise SystemExit(f"ERROR: {ia32_test_image} is not a valid PE image")
    ia32_test_pe = int.from_bytes(ia32_test_data[0x3C:0x40], "little")
    if (ia32_test_data[ia32_test_pe:ia32_test_pe + 4] != b"PE\0\0" or
            int.from_bytes(ia32_test_data[ia32_test_pe + 4:ia32_test_pe + 6], "little") != 0x014C or
            int.from_bytes(ia32_test_data[ia32_test_pe + 24 + 68:ia32_test_pe + 24 + 70], "little") != 10):
        raise SystemExit(f"ERROR: {ia32_test_image} has an invalid IA32 EFI optional header")
    print(f"PASS: IA32 OVMF test EFI application ({len(ia32_test_data)} bytes): {ia32_test_image.relative_to(ROOT)}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
