# QBoot-Hackintosh

An independent, lightweight boot manager project for Intel Macs and compatible x86 PCs.

> **Status:** Experimental Phase 1/2 engineering prototypes. The repository now has a two-stage Legacy BIOS path, buildable UEFI IA32/x86_64 applications, a host-tested read-only HFS+ catalog reader, and a CRC-checked MBR/GPT partition parser. **No macOS release is currently claimed to boot.**

QBoot is a boot manager, not an operating system, desktop, PE environment or disk maintenance suite. Its intended job is to discover boot choices, present a minimal menu, load a selected boot chain and transfer control safely.

## Implemented prototypes

### Legacy BIOS
- Stage 1 is a 512-byte boot sector and keeps its own instruction path within the original 8086 instruction set.
- Stage 1 loads eight reserved sectors for Stage 2 using INT 13h Extensions (EDD), with a CHS fallback for floppy-class BIOS drives.
- Stage 2 runs in real mode, performs a guarded 386/CPUID probe, reports long-mode capability when exposed, and collects an E820 memory map with an INT 12h fallback.
- Stage 2 recognizes MBR and primary GPT signatures for basic disk-label discovery. It does not yet enumerate all partitions or chainload them.
- QEMU serial smoke tests verify that Stage 1 enters Stage 2 and reaches the menu.

### UEFI
- Freestanding UEFI IA32 and x86_64 PE/COFF applications are built independently.
- The current UEFI prototype displays a text-mode shell and enumerates Block I/O handles.
- It does not yet locate HFS+ volumes through UEFI, load Apple boot.efi, or call LoadImage/StartImage.

### HFS+
- A portable, read-only HFS+/HFSX volume reader validates the volume header, reads the catalog B-tree leaf chain, locates /System/Library/CoreServices/boot.efi, and reads its data fork.
- Host tests use a synthetic HFS+ image. The reader currently supports the first eight fork extents and an ASCII exact-match path only; extents-overflow traversal, full Unicode case folding, HFS wrappers, journal replay and live-disk integration are not implemented.
- Finding boot.efi is discovery evidence, not proof that the firmware can load it or that macOS will boot.\n\n### Partition discovery core\n- A portable read-only parser validates MBR signatures, GPT header CRCs and GPT entry-array CRCs.\n- It recognizes Apple_HFS GPT partition GUIDs and legacy MBR type 0xAF.\n- The parser is host-tested but has not yet been connected to BIOS or UEFI live block-device discovery.

## Build and test

Requirements: Python 3, NASM, clang, lld-link and a C compiler. QEMU system-x86 is required for the BIOS emulator test.

~~~sh
make check
make core-test
make bios-image
make bios-test
make uefi-build
make test
~~~

Artifacts are written under build/:
- qboot-bios.img: experimental 1.44 MiB floppy image.
- uefi/ia32/BOOTIA32.EFI
- uefi/x86_64/BOOTX64.EFI

Do not write these prototype images to a real disk or overwrite an existing boot sector.

## Four phases

1. **Phase 1 — Foundation:** BIOS and UEFI firmware entry, safe CPU detection, memory/device discovery, boot selection and handoff.
2. **Phase 2 — Classic Intel OS X:** investigate and validate Intel Mac OS X 10.4–10.9, including historical EFI behavior, HFS+ and version-specific boot handoff.
3. **Phase 3 — Later macOS:** validated later Intel macOS support; investigate APFS, ACPI, SMBIOS, NVRAM and extension-loading integration.
4. **Phase 4 — Independent product:** independent configuration, refined graphical UI, system discovery, diagnostics, security review and release engineering.

A phase is complete only when its exit criteria have reproducible test evidence. The current prototypes advance Phase 1 and Phase 2 but do not complete either phase.

## Architecture scope

- x86 16-bit BIOS bootstrap, guarded 32-bit operations and x86_64.
- UEFI IA32 and UEFI x86_64 are separate firmware targets.
- Intel Macs and generic PCs require separate hardware/firmware validation.
- Apple Silicon requires a separate ARM64 and platform-security feasibility study.
- PowerPC is outside the initial x86 project scope.

**Important:** Running QBoot on an old x86 CPU does not mean that CPU can run macOS. CPU architecture, firmware, kernel requirements, graphics and drivers must be validated separately for each OS release.

## Project layout

~~~text
boot/       BIOS stages and UEFI applications
core/       portable boot-manager and filesystem logic
tests/      host and emulator regression tests
tools/      build and validation utilities
docs/       architecture, roadmap and compatibility records
.github/    CI workflows
~~~

## Principles

1. Compatibility claims require reproducible evidence.
2. Early code never assumes CPUID, protected mode, long mode, SSE, SSE2 or AVX without detection.
3. Graphics are optional; text mode remains available.
4. No existing bootloader or firmware variable is overwritten without explicit consent.
5. QBoot stays focused on boot selection and handoff.
6. Respect third-party licenses, Apple software licensing and platform security requirements.

## License

No project-wide license has been granted yet. All rights are reserved until a license is selected. Third-party components retain their own licenses.
