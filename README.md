# QBoot-Hackintosh

An independent, lightweight boot manager for Intel Macs and compatible x86 PCs.

> **Status:** Experimental Phase 1/2 prototypes. The repository contains a two-stage Legacy BIOS loader, UEFI IA32/x86_64 applications, GPT/MBR partition discovery, a read-only HFS+/HFSX reader and a UEFI boot.efi discovery/launch path. **No Mac OS X release is currently certified or claimed to boot.**

QBoot is a boot manager, not an operating system, desktop, PE environment or disk maintenance suite. Its purpose is to discover boot choices, present a clear menu, load the selected boot chain and transfer control without modifying user data.

## Current implementation

### Legacy BIOS
- Stage 1 is a 512-byte boot sector and uses the original 8086 instruction set.
- Stage 1 loads sixteen reserved sectors (up to 8 KiB) to physical address 0x8000 using INT 13h Extensions (EDD); floppy-class BIOS systems can use a same-track CHS fallback. EDD-unavailable (`QBD-BIOS-S1-EDD-0001`), EDD-read (`QBD-BIOS-S1-EDD-READ-0002`) and CHS-read (`QBD-BIOS-S1-CHS-READ-0003`) failures have stable error IDs; failed reads show the BIOS drive and raw AH status.
- Stage 2 performs guarded 386/CPUID capability checks, reports long-mode support, and collects up to 32 E820 entries with an INT 12h fallback.
- On 386+ EDD hard-disk boots it enumerates up to four MBR boot entries, including primary partitions and logical partitions reached through a bounded EBR chain. Extended containers are never offered as boot targets. A selected partition's first sector is read to 0x7C00, checked for the 0x55AA signature, and chainloaded.
- The BIOS path is deliberately MBR-only: Stage 2 occupies LBA 1-16, which overlaps a GPT primary header/table area. Use UEFI for GPT disks. EBR traversal is limited to 32 records, checks loops and container bounds, and is tested for valid chainload, malformed links, read/signature failures and the depth limit under QEMU.

### UEFI IA32 and x86_64
- Separate freestanding PE/COFF EFI applications are built and checked for the expected PE machine type and EFI_APPLICATION subsystem.
- The application is designed to enumerate UEFI Block I/O handles, validate a primary GPT or MBR partition table, identify Apple_HFS partitions, and search HFS+/HFSX volumes for /System/Library/CoreServices/boot.efi.
- Before handoff, the selected image is checked as PE/COFF: firmware-matching IA32/x86_64 machine, EFI Application subsystem, bounded headers/sections, and an entry point inside an executable section.
- The production path supplies both the in-memory image buffer and a source volume Device Path to UEFI LoadImage, then verifies the resulting Loaded Image parent/device/file-path context before StartImage.
- OVMF tests execute the production GPT/MBR Device Path builder and PE/COFF validator against a separately built child EFI image: the x86_64 EFI image is accepted and the IA32 mismatch is rejected before LoadImage. The test then checks Loaded Image context and executes the child through StartImage. This verifies the generic UEFI handoff mechanism only; Apple boot loaders may require additional platform state, and no OS X release or real Intel Mac is certified.

### Partition and HFS+ core
- The read-only partition parser validates primary or backup GPT headers and partition-array CRCs, detects overlapping partitions, and recognizes Apple_HFS GPT GUIDs and legacy MBR type 0xAF. The UEFI/core parser supports bounded EBR logical-partition traversal and 512-byte through 4-KiB logical blocks.
- The HFS+ reader validates HFS+ v4 / HFSX v5 volume headers, reads catalog and extents-overflow B-tree leaf chains, and finds /System/Library/CoreServices/boot.efi using Unicode 3.2 canonical decomposition and Apple's TN1150 FastUnicodeCompare mapping. HFSX binary mode remains case-sensitive and does not discard ignorable characters.
- The test suite includes synthetic HFS+/HFSX volumes, multi-leaf catalog traversal and extents-overflow records, primary/backup GPT validation, EBR logical partitions, MBR/GPT Apple_HFS discovery, valid/invalid PE/COFF images, valid/invalid HFS wrapper layouts, and HFS+ Alternate Volume Header recovery.
- Extents-overflow traversal is bounded to 64 extents per fork. The ExtentsFile is bootstrapped from inline extents and may extend itself through matching file-ID 3 overflow records found in already mapped leaf nodes; an inaccessible next node fails closed. Journaled volumes are only inspected when marked cleanly unmounted; inconsistent or dirty journaled volumes are refused. A damaged primary HFS+ volume header can be recovered from a validated Alternate Volume Header at the end of an exactly sized volume extent; a dirty/inconsistent primary header is never bypassed. QBoot does not replay journals or write to the volume. Unicode 3.2 query normalization and TN1150 name comparison are implemented for the current linear catalog-leaf lookup; full ordered B-tree index collation and genuine Apple-volume interoperability still require validation. The reader recognizes an HFS MDB wrapper with an embedded contiguous HFS+ volume and validates its allocation-block and embedded-extent bounds; unknown embedded volume types remain unsupported. The portable partition and HFS+ modules are connected to UEFI Block I/O; BIOS Stage 2 has its own bounded EBR traversal and supports logical MBR chainloading.

## Build and test

Requirements: Python 3, NASM, clang, lld-link and a C compiler. QEMU system-x86 is required for BIOS tests; OVMF is required for the UEFI runtime test.

~~~sh
make check
make core-test
make bios-image
make bios-test
make uefi-build
make uefi-test
make test
~~~

Artifacts are written under build/:
- qboot-bios.img: experimental 1.44 MiB floppy image.
- uefi/ia32/BOOTIA32.EFI
- uefi/x86_64/BOOTX64.EFI

Do not write these prototypes to a real disk or overwrite an existing boot sector.

## Phases

1. **Phase 1 — Foundation:** reliable BIOS/UEFI entry, CPU and memory discovery, boot selection and tested handoff.
2. **Phase 2 — Classic Intel OS X:** validate Intel Mac OS X 10.4–10.9 discovery and release-specific EFI handoff.
3. **Phase 3 — Later macOS:** later Intel macOS, APFS, ACPI, SMBIOS, NVRAM and extension-loading integration.
4. **Phase 4 — Independent product:** refined graphical UI, independent configuration, a versioned per-system/per-motherboard hardware profile database, centralized component catalog with deterministic conflict-free selection, diagnostics, security review and release engineering.

The current implementation advances Phase 1 and Phase 2 but **does not complete either phase**. See docs/ROADMAP.md, docs/PHASE2-BOOT-MATRIX.md, docs/HARDWARE-PROFILES.md and docs/COMPONENT-CATALOG.md for remaining acceptance requirements and the hardware/component database design.

## Failure reporting

QBoot must never show only a generic boot-failed message. Every observed failure identifies where it happened, what operation failed, the affected boot entry and device/file/component, the raw status when available, whether the cause is confirmed/probable/unknown, and safe next steps. If control has already been handed to an OS loader and QBoot cannot observe the later failure, QBoot must say so rather than guess. See [docs/BOOT-DIAGNOSTICS.md](docs/BOOT-DIAGNOSTICS.md).

## Compatibility principles

- QBoot's own CPU requirements are not the same as the selected OS's kernel requirements. An 8086-compatible Stage 1 does not mean that an 8086 can run macOS.
- CPUID, protected mode, long mode and later instruction features must never be assumed before detection.
- Graphics are optional; text mode remains the fallback.
- Compatibility claims require reproducible evidence for a specific CPU, firmware, Mac model or motherboard revision, and OS release. QBoot will maintain a versioned hardware-profile record for each contributed board/model and materially different revision.
- Each boot target resolves one effective machine profile. Components are centrally cataloged and shared by reference; conflicting drivers, patches or device owners are rejected before loading rather than competing.
- No existing bootloader, partition or firmware variable is overwritten without explicit consent.
- Apple Silicon and PowerPC are outside this x86 implementation.

## Project layout

~~~text
boot/       BIOS stages and UEFI applications
core/       portable memory, partition and filesystem logic
include/    freestanding interfaces
tests/      host and emulator regression tests
tools/      build and validation utilities
docs/       architecture, roadmap and compatibility records
.github/    CI workflow
~~~

## License

No project-wide license has been granted. All rights are reserved until a license is selected. Third-party components retain their own licenses.
