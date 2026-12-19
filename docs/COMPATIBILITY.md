# Compatibility Matrix

This document records evidence, not aspirations. Unknown means **not yet tested**.

## Firmware and CPU targets

| Target | Intended role | Current evidence | Status |
|---|---|---|---|
| Legacy BIOS, 16-bit entry | Stage 1 and Stage 2 | QEMU two-stage boot and memory-discovery smoke test | Emulator only |
| 8086/286 | Earliest CPU path | Stage 1 instruction subset is restricted; no period hardware test | Unverified |
| 386/486 | Guarded Stage 2 path | FLAGS/CPUID guard code; no period hardware test | Unverified |
| x86_64 PC, BIOS | Main legacy target | Diagnostic menu; no partition enumeration or OS handoff | Partial |
| UEFI IA32 | 32-bit EFI app | Build and PE checks; Block I/O/HFS+ discovery and EFI launch code compiled | Runtime unverified |
| UEFI x86_64 | 64-bit EFI app | Build and PE checks; Block I/O/HFS+ discovery and EFI launch code compiled | Runtime unverified |
| Intel Mac EFI | Apple firmware adapter | EFI path researched; no actual Mac model tested | Unverified |
| Apple Silicon | Separate architecture/security study | Not part of x86 boot core | Out of scope |
| PowerPC Mac | Historical architecture | Not part of initial project | Out of scope |

## Partition and filesystem targets

| Format | Current evidence | Status |
|---|---|---|
| MBR | BIOS stage recognizes signature; portable parser enumerates primary entries and recognizes type 0xAF | Host tests; BIOS adapter pending |
| GPT | Portable parser validates primary header and entry-array CRC, enumerates Apple_HFS GUIDs; UEFI code consumes it | Host tests; live firmware runtime unverified |
| HFS+ | Synthetic H+ image tests, catalog lookup and two-extent data read; UEFI code scans Apple_HFS candidates | Synthetic tests only |
| HFSX | Synthetic HX v5 validation tests | Synthetic tests only |
| Extents overflow | Not implemented | Unsupported |
| HFS wrapper | Not implemented | Unsupported |
| HFS journal replay | Not implemented | Unsupported |
| APFS | Not implemented | Out of Phase 2 scope |

The HFS reader supports only the first eight inline extents, exact ASCII path matching and synthetic test volumes. It is not a complete HFS+ implementation.

## Classic Intel OS X releases

| Release | Investigation target | QBoot evidence |
|---|---|---|
| Mac OS X 10.4 Tiger (Intel) | Historical Intel EFI and HFS+ loader layout | Not tested |
| Mac OS X 10.5 Leopard (Intel) | EFI handoff and loader behavior | Not tested |
| Mac OS X 10.6 Snow Leopard | 32/64-bit kernel choices and loader behavior | Not tested |
| Mac OS X 10.7 Lion | Installer and Recovery volume layout | Not tested |
| OS X 10.8 Mountain Lion | Release-specific EFI handoff and boot cache | Not tested |
| OS X 10.9 Mavericks | Installed, installer and Recovery paths | Not tested |

No OS X release in this matrix is currently claimed to boot. The UEFI LoadImage/StartImage path has not been run on real Intel Mac firmware. Its current source buffer is passed with a null device path, which may be insufficient for Apple boot.efi.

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
