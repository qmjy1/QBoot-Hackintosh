# QBoot-Hackintosh

An independent, lightweight macOS boot manager for PC and Intel Mac hardware.

> **Status:** Phase 1 implementation has started. The repository now contains an experimental Legacy BIOS boot-sector prototype. No macOS compatibility is claimed.

QBoot is a boot manager—not a general-purpose operating system, desktop, PE environment or disk utility suite. Its job is to discover boot choices, present a clear menu, load the selected boot chain and hand off control.

## Current implementation

The first executable milestone is a 16-bit Legacy BIOS boot sector:

- NASM builds an exactly 512-byte boot sector with the 0x55AA signature.
- The boot sector uses 8086-compatible instructions and starts in BIOS real mode.
- It displays a minimal text menu, reports the BIOS boot drive and accepts keyboard input.
- ESC shows basic diagnostics; R requests a BIOS reboot.
- COM1 serial output makes the boot UI testable in headless QEMU.
- GitHub Actions builds the floppy image and runs a QEMU boot smoke test.

This is deliberately a boot-sector/UI prototype, not yet an OS chainloader. It does not discover partitions, read filesystems, load kernels, probe CPU features, or start macOS. The CPU line in diagnostics reports the execution mode only; it is not a CPU identification result.

## Build and test

Requirements: Python 3 and NASM. QEMU system-x86 is additionally required for the emulator test.

~~~sh
make check
make bios-image
make bios-test
~~~

The image is written to build/qboot-bios.img as a 1.44 MiB floppy image. make bios-test boots it with QEMU and checks the serial-console menu. The image is an experimental artifact; do not install it to a real disk or overwrite an existing boot sector.

## Four phases

1. **Phase 1 — Foundation:** repository/build infrastructure, BIOS and UEFI entry prototypes, CPU feature detection, memory/device discovery, text menu and safe handoff.
2. **Phase 2 — Classic Intel OS X:** investigate and validate Intel Mac OS X 10.4–10.9, including historical firmware, kernels and filesystems.
3. **Phase 3 — Later macOS:** expand validated support across later Intel macOS releases; investigate APFS, ACPI, SMBIOS, NVRAM and extension-loading integration.
4. **Phase 4 — Independent product:** mature independent configuration, system discovery, polished graphical UI, diagnostics, security review and release engineering.

A phase is complete only with reproducible test evidence.

## Architecture scope

- x86 16-bit BIOS bootstrap, 32-bit x86 where feasible, and x86_64.
- UEFI IA32 and UEFI x86_64 as separate targets.
- Intel Macs are a target subject to model and firmware limitations.
- Apple Silicon requires a separate ARM64 and platform-security feasibility study; it is not part of the x86 boot core.
- PowerPC is outside the initial project scope.

**Important:** Running QBoot on a very old x86 CPU does not mean that CPU can run macOS. CPU instruction requirements, firmware, kernel architecture, graphics and drivers must be evaluated separately for each OS release.

## Project layout

~~~text
boot/       BIOS and UEFI entry stages
arch/       architecture-specific low-level code
core/       boot manager core and handoff logic
firmware/   firmware interfaces and platform discovery
fs/         read-only filesystem support experiments
drivers/    minimal boot-time drivers
ui/         text and graphical boot interfaces
config/     configuration format and examples
tests/      host and boot-image tests
tools/      build and validation utilities
docs/       architecture, roadmap and compatibility records
.github/    CI workflows
~~~

## Principles

1. Compatibility claims require reproducible evidence.
2. Early stages must not assume CPUID, protected mode, long mode, SSE, SSE2 or AVX before checking availability.
3. Graphics are optional; text mode remains available.
4. Never overwrite an existing bootloader or firmware variables without explicit consent.
5. Keep the product focused on booting and boot selection.
6. Respect third-party licenses, Apple software licensing and platform security requirements.

## License

No project-wide license has been granted yet. All rights are reserved until a license is selected. Third-party components retain their own licenses.
