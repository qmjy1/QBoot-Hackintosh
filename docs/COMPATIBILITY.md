# Compatibility Matrix

This document records evidence, not aspirations. Unknown means **not yet tested**.

## Firmware and CPU targets

| Target | Intended role | Status |
|---|---|---|
| Legacy BIOS, 16-bit x86 entry | Early bootstrap | QEMU smoke test passed; physical hardware not tested |
| 32-bit x86 | Intermediate boot path | Research |
| x86_64 PC | Main modern target | Planned |
| UEFI IA32 | 32-bit UEFI application | Planned |
| UEFI x86_64 | 64-bit UEFI application | Planned |
| Intel Mac EFI | Apple firmware adapter | Research |
| Apple Silicon | Separate architecture/security study | Out of initial scope |
| PowerPC Mac | Historical architecture | Out of initial scope |

## macOS release families

| Release family | Investigation target | Status |
|---|---|---|
| Mac OS X 10.4–10.5 Intel | Classic Intel releases | Not tested |
| Mac OS X 10.6–10.9 | Classic Intel releases | Not tested |
| OS X 10.10–10.11 | Later Intel releases | Not tested |
| macOS 10.12–10.15 | Later Intel releases | Not tested |
| macOS 11 and later | Modern Intel releases, release-specific | Not tested |

## Required evidence for each test

- QBoot commit and artifact hash.
- Exact CPU model and detected feature flags.
- Mainboard or Mac model identifier.
- Firmware type and version.
- Storage controller and disk layout.
- OS release and media provenance.
- Physical hardware or VM environment.
- Last successful milestone and complete failure message.
- Result classification: detection, loading, handoff, OS boot or usable operation.

Never infer compatibility from CPU family alone. Never claim all releases run on all processors.
