# Development Roadmap

## Phase 1 — Foundation

**Goal:** provide reliable firmware entry paths, basic platform discovery, a boot menu and safe handoff.

- [x] Define the Legacy BIOS Stage 1 execution contract.
- [x] Implement a 512-byte Stage 1 using 8086-compatible instructions.
- [x] Add a CI source guard against known post-8086 registers and instructions in BIOS Stage 1.
- [x] Add a CI source guard ensuring Stage 2's pre-386 startup, detection, menu, INT 12h fallback and early-return paths branch before 386+ instructions.
- [x] Load a second stage via EDD with a floppy CHS fallback.
- [x] Report Stage 1 EDD-unavailable, EDD-read and floppy CHS-read failures with stable error IDs, BIOS drive context and raw AH for failed reads; QEMU tests truncated hard-disk and floppy images.
- [x] Exercise the BIOS EBR 32-record depth limit with a valid in-container 33rd target and verify the reported LBA.
- [x] Add guarded pre-386/386+ and CPUID/long-mode checks.
- [x] Collect BIOS E820 memory entries with an INT 12h fallback.
- [x] Query the UEFI memory map with GetMemoryMap and report descriptor count and conventional memory under IA32/x86_64 OVMF without calling ExitBootServices.
- [x] Enumerate primary MBR partitions in BIOS Stage 2 on 386+ EDD disks.
- [x] Report BIOS MBR EDD-unavailable, sector-zero read, invalid signature and protective-GPT cases with stable diagnostics and drive context.
- [x] Expand BIOS Stage 1 loading from eight to sixteen reserved sectors (8 KiB maximum).
- [x] Validate a selected MBR partition boot-sector signature and chainload it in QEMU.
- [x] Distinguish BIOS chainload read failures from invalid VBR signatures, with stable error IDs, disk/partition context and raw BIOS status.
- [x] Keep BIOS Stage 1's 64-byte MBR partition-table region intact.
- [x] Build UEFI IA32 and x86_64 PE/COFF applications.
- [x] Enumerate UEFI Block I/O devices.
- [x] Add a read-only MBR/GPT parser with primary and backup GPT header CRC checks.
- [x] Add bounded EBR logical-partition traversal, partition-overlap rejection and 512-byte/4-KiB logical-block bounds checks to the portable parser.
- [x] Add BIOS QEMU and portable host regression tests.
- [x] Connect UEFI Block I/O to partition and HFS+ discovery.
- [x] Report rejected disk/partition candidates with a stable UEFI discovery stage and underlying HFS status.
- [x] Add a UEFI keyboard menu and LoadImage/StartImage call path.
- [x] Extend BIOS Stage 2 menu and chainloader to enumerate EBR logical partitions with bounded traversal, cycle detection and 32-record limit.
- [x] Report EBR read, signature, cycle, malformed link and logical-entry failures with stable IDs and affected LBA context.
- [ ] Perform broader physical BIOS validation.
- [ ] Validate UEFI boot menu and Block I/O behavior on actual IA32 and x86_64 firmware.
- [x] Construct standard GPT/MBR Hard Drive and FilePath Device Paths; validate Loaded Image parent/device/file-path context under OVMF.
- [x] Execute the IA32 EFI application under 32-bit OVMF/QEMU, including production Device Path, PE validation, LoadImage, Loaded Image context and StartImage checks.
- [x] Exercise the UEFI no-entry boot menu and keyboard quit path under both x86_64 and IA32 OVMF/QEMU.
- [ ] Validate this handoff on actual IA32/x86_64 firmware and Intel Mac firmware.
- [ ] Test CPU fallback behavior on physical pre-386, 386, 486 and modern systems.
- [ ] Perform memory-map, error-path, malformed-media and security testing on supported firmware.

**Current evidence:** GitHub Actions Run #125 (commit `44b7796`) passes synthetic HFS+/HFSX, multi-leaf Catalog/Extents B-tree, HFS-wrapper and Alternate Volume Header recovery tests, plus a 1,024-case deterministic HFS+ metadata mutation sweep under ASan/UBSan; partition/PE tests; BIOS Stage 1/Stage 2 boot; CI guards for the Stage 1 8086-compatible subset and Stage 2 pre-386 execution paths; QEMU 486-mode BIOS smoke; and nine BIOS EBR/VBR chainload/diagnostic scenarios (including the 32-record depth limit), two BIOS MBR-diagnostic drive-probe scenarios, and Stage 1 EDD/CHS truncated-media read-failure diagnostics with BIOS DL/AH evidence. Runs #123 and #125 verify ExtentsFile self-overflow resolution through a mapped third physical extent, rejection when the self-overflow mapping is missing, and regenerated Unicode 3.2/TN1150 tables, non-ASCII HFS+ name normalization and folding, HFSX binary-name behavior, invalid stored-name rejection and the Unicode test suite under ASan/UBSan. The BIOS Stage 2 image is 4,572 bytes against the expanded 8,192-byte reserved-area limit (sixteen sectors). It also passes IA32 and x86_64 EFI builds, x86_64 OVMF runtime validation, and a separate 32-bit OVMF runtime validation of the IA32 application. Both firmware architectures exercise GetMemoryMap (non-empty descriptor map and conventional-memory total), the production GPT/MBR Device Path builder, architecture-matched PE validator, LocateDevicePath, memory-buffer LoadImage, Loaded Image context, StartImage, and the no-entry menu's keyboard quit path. BIOS QEMU coverage includes valid two-EBR chainloading, multi-EBR cycle detection, out-of-container links, invalid EBR signatures and entries, EBR read failure, invalid VBR rejection and selected-VBR read-failure diagnostics. No physical IA32 firmware, physical legacy BIOS, physical Intel Mac firmware, genuine Apple HFS volume or macOS boot is certified.

**Exit criteria:** documented physical or firmware-emulator boot to the menu on each claimed BIOS/UEFI target, safe failure paths, and a reviewed handoff contract with reproducible test evidence.

## Phase 2 — Classic Intel Mac OS X (10.4–10.9)

**Goal:** discover classic Intel OS X installations and validate each release's boot path.

- [x] Document native Intel Mac EFI boot and distinguish it from BIOS/CSM.
- [x] Implement a read-only HFS+/HFSX volume-header and catalog B-tree prototype.
- [x] Locate /System/Library/CoreServices/boot.efi in synthetic HFS+ test media.
- [x] Validate Apple_HFS GPT GUID and legacy MBR 0xAF recognition.
- [x] Connect UEFI Block I/O, partition parsing and HFS+ boot-file discovery.
- [x] Add a UEFI LoadImage/StartImage launch path for a selected boot.efi buffer.
- [x] Validate boot.efi PE/COFF machine, PE32/PE32+ magic, EFI Application subsystem, section ranges and executable entry-point bounds before LoadImage.
- [x] Emit stable PE validation failure stages and preserve the specific validation status in UEFI diagnostics.
- [x] Honor catalog keyCompareType 0xCF using the TN1150 HFS+ comparison table and keyCompareType 0xBC using binary HFSX comparison.
- [x] Add bounded extents-overflow B-tree traversal for the CatalogFile and discovered boot.efi data fork, with synthetic overflow and multi-extent read tests.
- [x] Bootstrap an ExtentsFile with its inline extents, resolve reachable file-ID 3 self-overflow records in logical order, and validate the full leaf chain before using the tree.
- [x] Implement Unicode 3.2 HFS+ canonical decomposition, canonical ordering, algorithmic Hangul decomposition, exact TN1150 case folding/ignorable handling and HFSX binary-name comparison for catalog path lookup.
- [x] Detect HFS+ journaled, cleanly-unmounted and inconsistent volume flags; refuse unsafe states without replaying or writing the journal.
- [x] Read the HFS MDB wrapper fields and locate a contiguous embedded HFS+ volume with checked allocation-block/partition bounds; remain read-only and do not replay journals.
- [x] Recover a damaged primary HFS+ volume header from a validated Alternate Volume Header when its geometry exactly matches the candidate volume extent; never bypass a dirty/inconsistent primary header.
- [x] Run a deterministic 1,024-case HFS+ metadata mutation sweep under AddressSanitizer and UndefinedBehaviorSanitizer.
- [x] Validate GPT primary/backup header and entry-array CRCs, recover from a damaged primary header using the backup header, and detect EBR logical partitions in the portable parser.
- [x] Extend BIOS Stage 2 to list and chainload EBR logical partitions (separate from the UEFI/core parser).
- [x] Provide a standard volume Device Path and verify the resulting Loaded Image context under OVMF; Apple-specific compatibility remains unverified.
- [ ] Test OS X 10.4 Tiger, 10.5 Leopard, 10.6 Snow Leopard, 10.7 Lion, 10.8 Mountain Lion and 10.9 Mavericks separately.
- [ ] Test installer and Recovery media as separate boot entries.
- [ ] Test supported Intel Mac models and generic PC UEFI separately.
- [ ] Record per-release CPU architecture, firmware, loader image type, handoff result and boot milestone.

**Current limitation:** HFS+ tests use generated fixtures, not genuine Apple volumes. Unicode name lookup uses checked-in Unicode 3.2 decomposition/combining-class data and the Apple TN1150 FastUnicodeCompare mapping; catalog keys are validated as already HFS+-normalized. Full B-tree index-key collation/sorting is not used by the current linear leaf search and remains unimplemented. Extents-overflow resolution is bounded to 64 extents per fork. The ExtentsFile is bootstrapped from its inline extents and may extend itself only through matching file-ID 3 records found in already mapped leaf nodes; an inaccessible next node fails closed. Journaled volumes are accepted only when cleanly unmounted; dirty journaled or inconsistent volumes are refused. No journal replay or disk writes are performed. Generic GPT/MBR Device Path construction and Loaded Image context are verified under OVMF, but Apple-specific firmware behavior, Apple variables and real boot.efi handoff remain untested. No 10.4–10.9 release has been handed off or booted by QBoot.

**Exit criteria:** each supported release must have a reproducible test record on stated hardware, including successful discovery, loader validation, EFI handoff and a defined OS boot milestone. A parser test or successful LoadImage call alone is insufficient.

## Phase 3 — Later Intel macOS

- [ ] Research and validate later Intel macOS requirements.
- [ ] Investigate and implement APFS container and volume discovery.
- [ ] Define ACPI, SMBIOS and NVRAM integration boundaries.
- [ ] Investigate extension-loading integration and security implications.
- [ ] Test Intel PC and Intel Mac targets separately.
- [ ] Maintain a verified compatibility matrix.

## Phase 4 — Independent product

- [ ] Define a versioned hardware-profile schema and searchable profile index.
- [ ] Maintain a profile record for every contributed motherboard/system model and each materially different board revision.
- [ ] Record DMI/SMBIOS system and baseboard identity, BIOS/UEFI version, CPU identity, PCI subsystem IDs and relevant ACPI identifiers per profile.
- [ ] Define a centralized component catalog with stable IDs, versions, hashes, dependencies, conflicts, source and license metadata.
- [ ] Bundle QBoot-owned and legally redistributable components once; let multiple profiles reference the same catalog entry.
- [ ] Implement deterministic profile selection with exactly one effective motherboard profile per boot target.
- [ ] Implement dependency resolution, exclusive-device ownership and ACPI/device-property collision detection.
- [ ] Reject conflicting component sets before loading; never silently choose one based on file order.
- [ ] Provide manifests and official acquisition instructions for components that cannot legally be redistributed.
- [ ] Display the matched profile, selected component versions and match/conflict reasons.
- [ ] Design a unified boot diagnostic system with stable error IDs and stage-by-stage failure reports.
- [ ] Explain the exact failed stage, operation, observed evidence, cause confidence and safe next steps for every boot failure.
- [ ] Distinguish confirmed causes from probable or unknown causes; never invent a diagnosis.
- [ ] Preserve diagnostics across fallback attempts and provide text/serial fallback if the graphical UI fails.
- [ ] Add automated tests for exact matches, board revisions, ambiguous matches, dependency failures, duplicate providers, device ownership collisions, generic fallback and injected failures at every boot stage.
- [ ] Maintain per-profile hardware, firmware, macOS-version and test-evidence records.
- [ ] Finalize independent configuration format.
- [ ] Deliver a refined graphical UI and text fallback.
- [ ] Add full boot-entry discovery and diagnostics.
- [ ] Add configuration validation and backup/restore.
- [ ] Complete security review, documentation and release engineering.

See [Hardware Profile Database](HARDWARE-PROFILES.md), [Boot Component Catalog](COMPONENT-CATALOG.md) and [Boot Diagnostics](BOOT-DIAGNOSTICS.md).

## Out of scope

- General-purpose OS, desktop, PE or recovery suite.
- Guaranteeing that every x86 CPU can run every macOS release.
- Bypassing Apple security mechanisms or signature enforcement.
- Apple Silicon boot replacement without separate platform-security work.
- PowerPC support in the initial x86 project.
