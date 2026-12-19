# Development Roadmap

## Phase 1 — Foundation

**Goal:** establish reliable firmware entry paths and a minimal boot-manager shell.

- [x] Define the Legacy BIOS Stage 1 execution contract.
- [x] Implement a 512-byte 8086-instruction-set Stage 1 prototype.
- [x] Implement a two-stage BIOS loader with EDD and floppy CHS fallback.
- [x] Add guarded 386/CPUID probing and long-mode capability reporting.
- [x] Collect BIOS E820 memory-map entries with INT 12h fallback.
- [x] Add MBR/GPT signature recognition in the BIOS prototype.\n- [x] Add a portable read-only MBR/GPT parser with header and entry-array CRC validation.\n- [x] Recognize Apple_HFS GPT and legacy MBR 0xAF partition types.
- [x] Build UEFI IA32 and x86_64 text-mode applications.
- [x] Enumerate UEFI Block I/O handles in the prototype.
- [x] Add host and QEMU regression tests plus CI artifacts.
- [ ] Integrate the portable partition parser with BIOS and UEFI live block-device adapters.\n- [ ] Detect supported filesystems from enumerated partitions on both firmware paths.
- [ ] Add a validated, configurable boot-entry model and selection UI.
- [ ] Implement safe BIOS chainload and UEFI LoadImage/StartImage handoff.
- [ ] Complete firmware memory-map collection and ExitBootServices handoff for UEFI.
- [ ] Test CPU guards on real pre-386, 386, 486 and modern hardware.

**Current limitation:** BIOS Stage 2 is still a diagnostic real-mode shell. UEFI is a buildable text application and Block I/O enumerator, not a complete loader. No real hardware has been validated.

## Phase 2 — Classic Intel Mac OS X (10.4–10.9)

**Goal:** discover classic Intel Mac OS X installations and validate release-specific handoff.

- [x] Record the common Intel Mac EFI boot path and distinguish it from BIOS/CSM boot.
- [x] Document the HFS+ volume-header, catalog B-tree and file-fork/extent structures.
- [x] Implement a read-only HFS+/HFSX volume-header and catalog-leaf prototype.
- [x] Locate /System/Library/CoreServices/boot.efi in a synthetic HFS+ test volume.\n- [x] Discover Apple_HFS partition types in validated GPT/MBR tables.
- [ ] Integrate Apple_HFS partition discovery with BIOS and UEFI disk adapters.
- [ ] Add extents-overflow B-tree support and complete HFS+ Unicode comparison.
- [ ] Integrate the HFS+ reader with BIOS/UEFI block-device interfaces.
- [ ] Validate Intel Mac OS X 10.4, 10.5, 10.6, 10.7, 10.8 and 10.9 boot.efi handoff separately.
- [ ] Test legally obtained installation media on suitable Intel Mac hardware and documented VMs.
- [ ] Verify recovery and installer volume discovery by release.
- [ ] Record model-specific firmware and CPU limitations.

**Current limitation:** the HFS+ reader is host-tested against synthetic data only. It is not yet integrated into the firmware applications, and no release-specific Apple loader has been executed. Detection is not boot support.

## Phase 3 — Later Intel macOS

- [ ] Research release-specific boot and kernel requirements.
- [ ] Investigate APFS container and volume discovery.
- [ ] Define ACPI, SMBIOS and NVRAM integration boundaries.
- [ ] Investigate extension-loading integration and security implications.
- [ ] Test Intel PC and Intel Mac targets separately.
- [ ] Maintain a verified compatibility matrix.

## Phase 4 — Independent product

- [ ] Finalize independent configuration format.
- [ ] Deliver a minimal graphical UI and text fallback.
- [ ] Add full boot-entry discovery and clear error reporting.
- [ ] Add configuration validation and QBoot-config backup/restore.
- [ ] Add themes and optional lightweight effects.
- [ ] Complete security review, documentation and release process.
- [ ] Document safe installation and uninstallation.

## Out of scope for the initial four phases

- General-purpose OS, desktop, PE or recovery suite.
- Guaranteeing every x86 CPU can run every macOS release.
- Bypassing Apple security mechanisms or signature enforcement.
- Native Apple Silicon boot replacement without a separate feasibility/security review.
- PowerPC support in the initial x86 project.
