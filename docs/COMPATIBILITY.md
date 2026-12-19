# Compatibility Matrix

This document records evidence, not aspirations. Unknown means **not yet tested**.

## Firmware and CPU targets

| Target | Intended role | Current evidence | Status |
|---|---|---|---|
| Legacy BIOS, 16-bit entry | Stage 1 and Stage 2 | 512-byte MBR boot sector, Stage 2 and MBR VBR chainload in QEMU | Emulator only |
| 8086/286 | Earliest CPU path | Stage 1 instruction subset is restricted; no period hardware test | Unverified |
| 386/486 | Guarded Stage 2 and EDD path | FLAGS/CPUID guard code; QEMU uses a modern emulated CPU | Physical hardware unverified |
| x86_64 PC, BIOS | Legacy boot-manager target | MBR primary partitions can be chainloaded in QEMU | Emulator only |
| UEFI IA32 | 32-bit EFI app | PE/COFF build and machine/subsystem validation | Build only; runtime unverified |
| UEFI x86_64 | 64-bit EFI app | PE/COFF build; Block I/O/GPT/HFS+ discovery and LoadImage/StartImage code compiled | Runtime unverified |
| Intel Mac EFI | Apple firmware adapter | EFI boot path researched; no actual Mac model tested | Unverified |
| Apple Silicon | Separate architecture/security study | Not part of x86 boot core | Out of scope |
| PowerPC Mac | Historical architecture | Not part of initial project | Out of scope |

## Partition and filesystem targets

| Format | Current evidence | Status |
|---|---|---|
| MBR primary | BIOS Stage 2 enumerates up to four primary entries and chainloads a VBR after 0x55AA validation; host parser tests primary entries | QEMU + host tests; extended/logical partitions unsupported |
| GPT primary | Portable parser validates header and entry-array CRC; UEFI code uses it to discover Apple_HFS entries | Host tests and EFI build; firmware runtime unverified |
| HFS+ | Synthetic H+ tests cover catalog traversal, ASCII case-folded lookup and a file read crossing two extents; UEFI code integrates the reader | Synthetic tests only |
| HFSX | Synthetic HX v5 test covers binary case-sensitive catalog comparison | Synthetic tests only |
| Extents overflow | Not implemented | Unsupported |
| Full Unicode normalization/collation | Not implemented | Unsupported |
| HFS wrapper | Not implemented | Unsupported |
| HFS journal replay | Not implemented | Unsupported |
| APFS | Not implemented | Out of Phase 2 scope |

The HFS reader supports the first eight inline extents in each fork. It handles ASCII path comparison according to the catalog B-tree comparison type, but it does not implement the complete HFS+ Unicode normalization and collation rules.

The BIOS Stage 2 occupies LBA 1-8. This layout is for legacy MBR disks only; LBA 1 is the GPT primary header. Use UEFI for GPT disks.

## Classic Intel OS X releases

| Release | Investigation target | QBoot evidence |
|---|---|---|
| Mac OS X 10.4 Tiger (Intel) | Historical Intel EFI and HFS+ loader layout | Not tested |
| Mac OS X 10.5 Leopard (Intel) | EFI handoff and loader behavior | Not tested |
| Mac OS X 10.6 Snow Leopard | 32/64-bit kernel choices and loader behavior | Not tested |
| Mac OS X 10.7 Lion | Installer and Recovery volume layout | Not tested |
| OS X 10.8 Mountain Lion | Release-specific EFI handoff and boot cache | Not tested |
| OS X 10.9 Mavericks | Installed, installer and Recovery paths | Not tested |

No OS X release in this matrix is currently claimed to boot. The UEFI LoadImage/StartImage path has not been run on real Intel Mac firmware. The x86_64 application entry and Block I/O path are exercised separately under OVMF/QEMU. Its current source buffer is passed with a null device path, which may be insufficient for Apple boot.efi.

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
