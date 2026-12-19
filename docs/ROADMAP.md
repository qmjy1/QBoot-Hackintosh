# Development Roadmap

## Phase 1 — Foundation

**Goal:** provide reliable firmware entry paths, basic platform discovery, a boot menu and safe handoff.

- [x] Define the Legacy BIOS Stage 1 execution contract.
- [x] Implement a 512-byte Stage 1 using 8086-compatible instructions.
- [x] Load a second stage via EDD with a floppy CHS fallback.
- [x] Add guarded pre-386/386+ and CPUID/long-mode checks.
- [x] Collect BIOS E820 memory entries with an INT 12h fallback.
- [x] Enumerate primary MBR partitions in BIOS Stage 2 on 386+ EDD disks.
- [x] Validate a selected MBR partition boot-sector signature and chainload it in QEMU.
- [x] Keep BIOS Stage 1's 64-byte MBR partition-table region intact.
- [x] Build UEFI IA32 and x86_64 PE/COFF applications.
- [x] Enumerate UEFI Block I/O devices.
- [x] Add a read-only MBR/GPT parser with primary GPT CRC checks.
- [x] Add BIOS QEMU and portable host regression tests.
- [x] Connect UEFI Block I/O to partition and HFS+ discovery.
- [x] Add a UEFI keyboard menu and LoadImage/StartImage call path.
- [x] Execute a dedicated UEFI test application under OVMF/QEMU and validate Block I/O enumeration.
- [ ] Add extended/logical MBR partition support and broader physical BIOS validation.
- [ ] Validate UEFI boot menu and Block I/O behavior on actual IA32 and x86_64 firmware.
- [ ] Provide and validate the appropriate device path and loaded-image context for child EFI applications.
- [ ] Test CPU fallback behavior on physical pre-386, 386, 486 and modern systems.
- [ ] Perform memory-map, error-path, malformed-media and security testing on supported firmware.

**Current evidence:** GitHub Actions verifies the 512-byte MBR-compatible BIOS sector, Stage 1→Stage 2 boot, primary MBR VBR chainload, firmware memory reporting, host HFS+/GPT tests, IA32/x86_64 EFI builds, and x86_64 UEFI runtime execution plus Block I/O discovery under OVMF/QEMU. It does not prove physical Intel Mac firmware compatibility or Apple boot.efi handoff.

**Exit criteria:** documented physical or firmware-emulator boot to the menu on each claimed BIOS/UEFI target, safe failure paths, and a reviewed handoff contract with reproducible test evidence.

## Phase 2 — Classic Intel Mac OS X (10.4–10.9)

**Goal:** discover classic Intel OS X installations and validate each release's boot path.

- [x] Document native Intel Mac EFI boot and distinguish it from BIOS/CSM.
- [x] Implement a read-only HFS+/HFSX volume-header and catalog B-tree prototype.
- [x] Locate /System/Library/CoreServices/boot.efi in synthetic HFS+ test media.
- [x] Validate Apple_HFS GPT GUID and legacy MBR 0xAF recognition.
- [x] Connect UEFI Block I/O, partition parsing and HFS+ boot-file discovery.
- [x] Add a UEFI LoadImage/StartImage launch path for a selected boot.efi buffer.
- [x] Honor the catalog B-tree keyCompareType for ASCII case-folded HFS+ and binary HFSX path lookup.
- [ ] Add extents-overflow B-tree traversal and complete Unicode normalization/case-folding behavior.
- [ ] Add HFS wrapper handling and robust journal policy; remain read-only.
- [ ] Handle GPT backup headers and extended/logical MBR partitions.
- [ ] Provide correct EFI device path and loaded-image context where required by Apple loaders.
- [ ] Test OS X 10.4 Tiger, 10.5 Leopard, 10.6 Snow Leopard, 10.7 Lion, 10.8 Mountain Lion and 10.9 Mavericks separately.
- [ ] Test installer and Recovery media as separate boot entries.
- [ ] Test supported Intel Mac models and generic PC UEFI separately.
- [ ] Record per-release CPU architecture, firmware, loader image type, handoff result and boot milestone.

**Current limitation:** HFS+ tests use generated fixtures, not genuine Apple volumes. The UEFI app has not been run on physical firmware. Its LoadImage source is an in-memory buffer with a null device path; Apple boot.efi may need additional device-path and platform state. No 10.4–10.9 release has been handed off or booted by QBoot.

**Exit criteria:** each supported release must have a reproducible test record on stated Intel Mac/PC hardware, including successful discovery, loader validation, EFI handoff and a defined OS boot milestone. A parser test or successful LoadImage call alone is insufficient.

## Phase 3 — Later Intel macOS

- [ ] Research and validate later Intel macOS requirements.
- [ ] Investigate APFS container and volume discovery.
- [ ] Define ACPI, SMBIOS and NVRAM integration boundaries.
- [ ] Investigate extension-loading integration and security implications.
- [ ] Test Intel PC and Intel Mac targets separately.
- [ ] Maintain a verified compatibility matrix.

## Phase 4 — Independent product

- [ ] Define a versioned hardware-profile schema and searchable profile index.
- [ ] Maintain a profile record for every contributed motherboard/system model and each materially different board revision.
- [ ] Record DMI/SMBIOS system and baseboard identity, BIOS/UEFI version, CPU identity, PCI subsystem IDs and relevant ACPI identifiers per profile.
- [ ] Bundle QBoot-owned, legally redistributable profile configuration and matching fragments; use manifests and hashes for third-party components that cannot be redistributed.
- [ ] Implement deterministic exact-match ranking, ambiguity handling and a conservative generic fallback.
- [ ] Display the matched profile, identifiers and confidence/reasoning to the user; never silently apply an ambiguous or unverified profile.
- [ ] Add automated tests for exact matches, board revisions, conflicting identifiers and generic fallback.
- [ ] Maintain per-profile hardware, firmware, macOS-version and test-evidence records.
- [ ] Finalize independent configuration format.
- [ ] Deliver a refined graphical UI and text fallback.
- [ ] Add full boot-entry discovery and diagnostics.
- [ ] Add configuration validation and backup/restore.
- [ ] Complete security review, documentation and release engineering.

See [Hardware Profile Database](HARDWARE-PROFILES.md) for the profile schema requirements, matching policy, repository layout and licensing rules.

## Out of scope

- General-purpose OS, desktop, PE or recovery suite.
- Guaranteeing that every x86 CPU can run every macOS release.
- Bypassing Apple security mechanisms or signature enforcement.
- Apple Silicon boot replacement without separate platform-security work.
- PowerPC support in the initial x86 project.
