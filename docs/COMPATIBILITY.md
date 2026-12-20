# Compatibility Matrix

This document records evidence, not aspirations. Unknown means **not yet tested**.

## Firmware and CPU targets

| Target | Intended role | Current evidence | Status |
|---|---|---|---|
| Legacy BIOS, 16-bit entry | Stage 1 and Stage 2 | 512-byte MBR boot sector, Stage 2 and MBR VBR chainload in QEMU | Emulator only |
| 8086/286 | Earliest CPU path | CI source guards check Stage 1 and Stage 2 pre-386 startup/detection/menu/INT 12h fallback paths; MBR/EDD scanning and E820 are gated to 386+ | Source guards only; no period hardware test |
| 386/486 | Stage 2 and EDD path | The guarded 386+ path enables E820 and MBR/EDD scanning; QEMU 486-mode BIOS smoke passes, but no 386/486 physical system has been tested | Physical hardware unverified |
| x86_64 PC, BIOS | Legacy boot-manager target | QEMU selects and chainloads the second logical partition; cycle, out-of-container EBR link, invalid EBR signature and invalid VBR signature are rejected safely | Emulator only |
| UEFI IA32 | 32-bit EFI app | IA32 OVMF executes the IA32 QBoot test application, reads a non-empty UEFI memory map, and exercises the production GPT/MBR Device Path builder, IA32 PE validator, LoadImage/StartImage child and keyboard menu quit path | Generic IA32 OVMF tested; physical firmware unverified |
| UEFI x86_64 | 64-bit EFI app | x86_64 OVMF executes the x64 QBoot test application, reads a non-empty UEFI memory map, and exercises the production GPT/MBR Device Path builder, x64 PE validator, LoadImage/StartImage child and keyboard menu quit path | Generic x86_64 OVMF tested; Apple loader and real firmware unverified |
| Intel Mac EFI | Apple firmware adapter | EFI boot path researched; no actual Mac model tested | Unverified |
| Apple Silicon | Separate architecture/security study | Not part of x86 boot core | Out of scope |
| PowerPC Mac | Historical architecture | Not part of initial project | Out of scope |

## Partition and filesystem targets

| Format | Current evidence | Status |
|---|---|---|
| MBR primary | BIOS Stage 2 enumerates up to four primary entries; portable parser validates primary entries and rejects overlaps | QEMU + host tests |
| MBR extended/logical | Portable parser and BIOS Stage 2 follow bounded EBR chains (maximum 32), detect loops and reject malformed/out-of-container links; BIOS menu exposes up to four primary/logical entries | Synthetic host tests and QEMU chainload of the second logical partition; physical media unverified |
| GPT primary/backup | Portable parser validates header and full entry-array CRCs and can recover from a damaged primary header using a valid backup table | Synthetic host tests; firmware runtime unverified |
| HFS+ | Synthetic tests cover catalog traversal, Unicode 3.2 decomposition, TN1150 case folding, HFSX binary names, extents overflow, multi-extent reads, wrapper/alternate-header handling, journal safety and 1,024 deterministic metadata mutations under ASan/UBSan | Synthetic tests only; genuine Apple volumes untested |
| HFSX | Synthetic HX v5 test covers binary case-sensitive catalog comparison | Synthetic tests only |
| Extents overflow | Bounded lookup for CatalogFile and boot.efi data-fork extents; ExtentsFile bootstraps from inline extents and resolves its own ordered overflow records before full-chain validation; 64 extents maximum per fork | Synthetic self-overflow and file-overflow fixture; genuine-volume coverage required |
| PE/COFF loader validation | Checks firmware architecture, PE32/PE32+, EFI Application subsystem, header/section bounds and executable entry-point location; x64 and IA32 OVMF run the production validator on architecture-matched child EFI images and reject opposite-architecture images | Synthetic host and both OVMF child-image tests; genuine Apple boot.efi files not yet validated |
| Unicode path-name comparison | Unicode 3.2 canonical decomposition/order plus TN1150 HFS+ case folding; HFSX keyCompareType 0xBC remains binary and case-sensitive | Synthetic tests; full B-tree index collation/search and genuine-volume verification remain incomplete |
| HFS wrapper | Reads HFS MDB and locates a contiguous embedded HFS+ volume using TN1150 fields; checks allocation-block alignment and outer/inner bounds; read-only | Synthetic valid/invalid wrapper fixtures; genuine Apple wrapper volumes untested |
| HFS Alternate Volume Header | Recovers from a damaged primary header only when the alternate at the end of an exactly sized volume extent has valid identity and geometry; dirty/inconsistent primary state is never bypassed | Synthetic raw-volume and HFS-wrapper fixtures; genuine Apple volumes untested |
| HFS journal state | Detects journaled/clean-unmounted/inconsistent flags; rejects dirty journaled or inconsistent volumes; never replays or writes | Synthetic flag/policy tests; genuine journaled media untested |\n| HFS journal replay | Not implemented by design | Unsupported |
| APFS | Not implemented | Out of Phase 2 scope |

The HFS reader combines inline extents with matching extents-overflow B-tree records for the CatalogFile and selected boot.efi file, bounded to 64 extents per fork. The ExtentsFile fork is bootstrapped from its inline extents; reachable file-ID 3 overflow records are appended in order before validating the complete leaf chain. Path lookup now normalizes UTF-8 queries with the fixed Unicode 3.2 tables and applies TN1150 FastUnicodeCompare for HFS+. It scans validated catalog leaf records rather than traversing index nodes, so full ordered B-tree collation/search is still not implemented.

The BIOS Stage 2 occupies LBA 1-16. This layout is for legacy MBR disks only; LBA 1 is the GPT primary header. Use UEFI for GPT disks.

## Classic Intel OS X releases

| Release | Investigation target | QBoot evidence |
|---|---|---|
| Mac OS X 10.4 Tiger (Intel) | Historical Intel EFI and HFS+ loader layout | Not tested |
| Mac OS X 10.5 Leopard (Intel) | EFI handoff and loader behavior | Not tested |
| Mac OS X 10.6 Snow Leopard | 32/64-bit kernel choices and loader behavior | Not tested |
| Mac OS X 10.7 Lion | Installer and Recovery volume layout | Not tested |
| OS X 10.8 Mountain Lion | Release-specific EFI handoff and boot cache | Not tested |
| OS X 10.9 Mavericks | Installed, installer and Recovery paths | Not tested |

No OS X release in this matrix is currently claimed to boot. The generic UEFI LoadImage/StartImage path, GPT/MBR Device Path construction, architecture-matched PE validation and no-entry keyboard menu path are exercised under both x86_64 and IA32 OVMF/QEMU using test child images. No genuine Apple boot.efi has yet been validated or run on real Intel Mac firmware.

## Hardware profile coverage

A separate hardware-profile record is planned for each contributed motherboard/system model and each materially different board revision. The database is not yet implemented and no motherboard-specific profile should be considered available until it has a record with exact identifiers and reproducible test evidence. See [HARDWARE-PROFILES.md](HARDWARE-PROFILES.md).

| Profile field | Required record |
|---|---|
| System identity | DMI/SMBIOS manufacturer, product and version |
| Board identity | Baseboard manufacturer, product and revision |
| Firmware | BIOS/UEFI vendor, version, date and boot mode |
| Platform IDs | CPU identity, PCI vendor/device/subsystem IDs and relevant ACPI IDs |
| Tested combinations | macOS release/build, QBoot commit, hardware and test outcome |
| Profile state | Unverified, experimental or verified, with limitations |

## Required evidence for each compatibility claim

- QBoot commit and artifact hash.
- Exact CPU and feature flags.
- Mainboard or Mac model identifier.
- Firmware type and version.
- Storage controller and disk layout.
- OS release/build and lawful media provenance.
- Physical hardware or VM environment.
- Whether firmware loaded the EFI image, whether it returned, and the last successful boot milestone.
- Classification: detected, loaded, handoff tested, OS booted or usable.
