# QBoot-Hackintosh

An independent, lightweight macOS boot manager for PC and Intel Mac hardware.

> **Status:** Initial project scaffold. No macOS compatibility is claimed yet.

QBoot is intentionally a boot manager—not a general-purpose operating system, desktop, PE environment or disk utility suite. Its job is to discover boot choices, present a clear menu, load the selected boot chain and hand off control.

## Goals

- Legacy BIOS and UEFI support, developed as distinct entry paths.
- Early boot code that does not assume modern CPU instructions.
- Intel PC and Intel Mac compatibility research.
- A polished, minimal boot picker with a mandatory text fallback.
- Safe coexistence with existing boot managers and operating systems.
- Reproducible tests and evidence-based compatibility claims.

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

## Initial layout

```text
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
```

The initial scaffold does not yet produce a bootable image. Build instructions will be added with the first executable Phase 1 milestone.

## Principles

1. Compatibility claims require reproducible evidence.
2. Early stages must not assume CPUID, protected mode, long mode, SSE, SSE2 or AVX before checking availability.
3. Graphics are optional; text mode remains available.
4. Never overwrite an existing bootloader or firmware variables without explicit consent.
5. Keep the product focused on booting and boot selection.
6. Respect third-party licenses, Apple software licensing and platform security requirements.

## License

No project-wide license has been granted yet. All rights are reserved until a license is selected. Third-party components retain their own licenses.
