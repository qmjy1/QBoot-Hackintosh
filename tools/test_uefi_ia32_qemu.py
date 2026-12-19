#!/usr/bin/env python3
"""Run the IA32 UEFI test application under 32-bit OVMF/QEMU."""
from __future__ import annotations

import shutil
import subprocess
import sys
import time
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    qemu = shutil.which("qemu-system-i386") or shutil.which("qemu-system-x86_64")
    if not qemu:
        print("ERROR: QEMU x86 system emulation is required", file=sys.stderr)
        return 2

    ovmf_dir = Path("/usr/share/OVMF")
    code = ovmf_dir / "OVMF32_CODE_4M.fd"
    variables = ovmf_dir / "OVMF32_VARS_4M.fd"
    if not code.is_file() or not variables.is_file():
        print("ERROR: IA32 OVMF firmware is missing (install ovmf-ia32)", file=sys.stderr)
        return 2

    test_dir = ROOT / "build" / "uefi" / "qemu-test-ia32"
    test_efi = test_dir / "BOOTIA32.EFI"
    test_child = test_dir / "QBOOT-TEST-CHILD.EFI"
    if not test_efi.is_file() or not test_child.is_file():
        print("ERROR: IA32 OVMF test EFI image or child image is missing", file=sys.stderr)
        return 2

    build = ROOT / "build" / "uefi" / "ovmf-ia32-test"
    boot_path = build / "esp" / "EFI" / "BOOT"
    boot_path.mkdir(parents=True, exist_ok=True)
    shutil.copy2(test_efi, boot_path / "BOOTIA32.EFI")
    shutil.copy2(test_child, boot_path / "QBOOT-TEST-CHILD.EFI")
    vars_copy = build / "OVMF32_VARS.fd"
    debug_log = build / "ovmf-ia32-debug.log"
    shutil.copy2(variables, vars_copy)
    debug_log.unlink(missing_ok=True)

    command = [
        qemu, "-machine", "q35,accel=tcg", "-m", "256M",
        "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
        "-drive", f"if=pflash,format=raw,file={vars_copy}",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"if=none,id=usbdisk,format=raw,file=fat:rw:{build / 'esp'}",
        "-device", "usb-storage,drive=usbdisk,bootindex=1",
        "-chardev", f"file,id=debugcon,path={debug_log}",
        "-device", "isa-debugcon,iobase=0xE9,chardev=debugcon",
        "-device", "isa-debug-exit,iobase=0xF4,iosize=0x01",
        "-display", "none", "-serial", "none", "-monitor", "stdio",
        "-net", "none", "-no-reboot",
    ]
    print("+", " ".join(command))
    process = subprocess.Popen(
        command, cwd=ROOT, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
    )
    deadline = time.monotonic() + 25.0
    menu_key_sent = False
    while time.monotonic() < deadline and process.poll() is None:
        try:
            current_debug = debug_log.read_text(encoding="utf-8", errors="replace")
        except FileNotFoundError:
            current_debug = ""
        if not menu_key_sent and "QBOOT_UEFI_MENU_RENDERED" in current_debug:
            if process.stdin is not None:
                process.stdin.write("sendkey q\n")
                process.stdin.flush()
                menu_key_sent = True
        time.sleep(0.05)

    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
        output = process.communicate()[0] or ""
        print("FAIL: IA32 OVMF did not reach the UEFI test completion signal")
        try:
            print(debug_log.read_text(encoding="utf-8", errors="replace")[-4000:])
        except FileNotFoundError:
            print("No IA32 OVMF debug-port output was captured.")
        if output:
            print(output[-4000:])
        return 1

    output = process.communicate()[0] or ""
    return_code = process.returncode
    debug_output = ""
    try:
        debug_output = debug_log.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        pass

    required = (
        "QBOOT_UEFI_TEST_PASS",
        "QBOOT_MEMORY_MAP_PASS",
        "QBOOT_MEMORY_MAP_DESCRIPTORS=",
        "QBOOT_MEMORY_MAP_CONVENTIONAL_MB=",
        "QBOOT_UEFI_MENU_RENDERED",
        "QBOOT_UEFI_MENU_EXITED",
        "QBOOT_TEST_GPT_HARDDRIVE_NODE_PASS",
        "QBOOT_TEST_MBR_HARDDRIVE_NODE_PASS",
        "QBOOT_TEST_MBR_LOGICAL_REJECT_PASS",
        "QBOOT_TEST_DEVICE_PATH_RESOLVED",
        "QBOOT_TEST_CHILD_PE_VALIDATED",
        "QBOOT_TEST_LOADED_IMAGE_CONTEXT_PASS",
        "QBOOT_TEST_START_IMAGE_PASS",
        "QBOOT_LOADIMAGE_DEVICEPATH_PASS",
        "QBOOT_CHILD_EFI_RAN",
    )
    missing = [marker for marker in required if marker not in debug_output]
    memory_mb = re.search(r"QBOOT_MEMORY_MAP_CONVENTIONAL_MB=(\d+)", debug_output)
    if not memory_mb or int(memory_mb.group(1)) <= 0:
        missing.append("non-zero conventional-memory total")
    if return_code != 33 or missing:
        print(f"FAIL: IA32 OVMF test exited with {return_code}")
        if missing:
            print("Missing markers: " + ", ".join(missing))
        print(debug_output[-4000:] if debug_output else "No IA32 UEFI debug-port output was captured.")
        if output:
            print(output[-4000:])
        return 1

    print("PASS: 32-bit OVMF executed the IA32 QBoot EFI application")
    print("PASS: production GPT/MBR Device Path builder and IA32 PE validator")
    print("PASS: LocateDevicePath, memory-buffer LoadImage and Loaded Image context")
    print("PASS: IA32 child EFI application executed through StartImage")
    print(debug_output.strip())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
