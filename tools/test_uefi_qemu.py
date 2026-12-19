#!/usr/bin/env python3
"""Run the x86_64 UEFI test application under OVMF/QEMU."""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def find_pair(base: Path, stem: str) -> Path | None:
    candidates = (
        base / f"OVMF_{stem}.fd",
        base / f"OVMF_{stem}_4M.fd",
        base / f"OVMF_{stem}_4M.secboot.fd",
    )
    return next((p for p in candidates if p.is_file()), None)


def main() -> int:
    qemu = shutil.which("qemu-system-x86_64")
    if not qemu:
        print("ERROR: qemu-system-x86_64 is required", file=sys.stderr)
        return 2

    ovmf_dir = Path("/usr/share/OVMF")
    code = find_pair(ovmf_dir, "CODE")
    variables = find_pair(ovmf_dir, "VARS")
    if not code or not variables:
        print("ERROR: OVMF_CODE.fd and OVMF_VARS.fd were not found", file=sys.stderr)
        return 2

    test_efi = ROOT / "build" / "uefi" / "qemu-test" / "BOOTX64.EFI"
    if not test_efi.is_file():
        print(f"ERROR: test EFI image missing: {test_efi}", file=sys.stderr)
        return 2

    build = ROOT / "build" / "uefi" / "ovmf-test"
    boot_path = build / "esp" / "EFI" / "BOOT"
    boot_path.mkdir(parents=True, exist_ok=True)
    shutil.copy2(test_efi, boot_path / "BOOTX64.EFI")
    vars_copy = build / "OVMF_VARS.fd"
    debug_log = build / "ovmf-debug.log"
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
        "-display", "none", "-serial", "none", "-monitor", "none",
        "-net", "none", "-no-reboot", "-no-shutdown",
    ]
    print("+", " ".join(command))
    try:
        result = subprocess.run(
            command, cwd=ROOT, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=25, check=False,
        )
    except subprocess.TimeoutExpired:
        print("FAIL: OVMF did not reach the UEFI test completion signal")
        try:
            print(debug_log.read_text(encoding="utf-8", errors="replace")[-4000:])
        except FileNotFoundError:
            print("No UEFI debug-port output was captured.")
        return 1

    # isa-debug-exit returns (value << 1) | 1; 0x10 is the success marker.
    debug_output = ""
    try:
        debug_output = debug_log.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        pass

    if result.returncode != 33 or "QBOOT_UEFI_TEST_PASS" not in debug_output:
        output = result.stdout.decode("utf-8", errors="replace") if result.stdout else ""
        print(f"FAIL: OVMF test exited with {result.returncode}")
        print(debug_output[-4000:] if debug_output else "No UEFI debug-port output was captured.")
        if output:
            print(output[-4000:])
        return 1

    print("PASS: OVMF executed the x86_64 QBoot EFI application")
    print("PASS: UEFI Block I/O enumeration found a present media handle")
    print("PASS: EFI application reached the post-discovery test point")
    print(debug_output.strip())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
