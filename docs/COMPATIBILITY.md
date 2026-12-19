# Compatibility Matrix

This document records evidence, not aspirations. Unknown means **not yet tested**.

## Firmware and CPU targets

| Target | Intended role | Current evidence | Status |
|---|---|---|---|
| Legacy BIOS, 16-bit entry | Stage 1 | QEMU two-stage boot smoke test | Emulator only |
| 8086/286 | Earliest CPU execution | Stage 1 instruction set restricted; real hardware not tested | Unverified |
| 386/486 | Stage 2 guarded path | FLAGS/CPUID guard in code; no period hardware test | Unverified |
| x86_64 PC, BIOS | Main legacy target | BIOS shell only; no OS handoff | Partial |
| UEFI IA32 | 32-bit EFI application | PE/COFF build; firmware execution not tested | Build only |
| UEFI x86_64 | 64-bit EFI application | PE/COFF build; firmware execution not tested | Build only |
| Intel Mac EFI | Apple firmware adapter | Historical path documented; no Mac hardware validation | Research |
| Apple Silicon | Separate architecture/security study | Not part of x86 boot core | Out of scope |
| PowerPC Mac | Historical architecture | Not part of initial project | Out of scope |

## Disk and filesystem targets

| Format | Current evidence | Status |
|---|---|---|
| MBR | BIOS stage 2 recognizes the boot signature | Signature only |
| GPT | Core parser validates primary header and entry-array CRCs; BIOS stage 2 separately recognizes the signature | Host parser test; firmware integration pending |
| HFS+ | Host parser validates synthetic H+ / HX volume headers, walks catalog leaf nodes, finds boot.efi and reads across two extents | Synthetic test only |
| HFSX | Signature accepted by parser; live-volume test pending | Not validated |
| HFS wrapper | Not implemented | Unsupported |
| APFS | Not implemented | Unsupported |

The HFS+ parser currently supports the first eight extents in each fork. Extents-overflow B-tree traversal, HFS+ Unicode case folding, HFS journal replay and live firmware block I/O integration remain incomplete.

## Classic Intel OS X releases

| Release | Investigation target | QBoot evidence |
|---|---|---|
| Mac OS X 10.4 Tiger (Intel) | Historical Apple EFI and HFS+ boot.efi | Not tested |
| Mac OS X 10.5 Leopard (Intel) | EFI handoff and release-specific loader behavior | Not tested |
| Mac OS X 10.6 Snow Leopard | 32/64-bit kernel choices and loader behavior | Not tested |
| Mac OS X 10.7 Lion | Installer/Recovery layout and loader behavior | Not tested |
| OS X 10.8 Mountain Lion | Release-specific EFI handoff | Not tested |
| OS X 10.9 Mavericks | Release-specific EFI handoff | Not tested |

The common EFI loader path and HFS+ on-disk structures are not sufficient to claim that any of these releases boots. Each release requires separate media, firmware and hardware testing.

## Required evidence for each compatibility claim

- QBoot commit and artifact hash.
- Exact CPU model and feature flags.
- Mainboard or Mac model identifier.
- Firmware type and version.
- Storage controller and disk layout.
- OS release and lawful media provenance.
- Physical hardware or VM environment.
- Last successful milestone and complete failure message.
- Result classification: detection, loading, handoff, OS boot or usable operation.
