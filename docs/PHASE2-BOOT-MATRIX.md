# Phase 2 — Classic Intel Mac OS X Boot Investigation

## Common boot-chain facts

On Intel Macs, the native path uses EFI to locate and launch Apple's boot.efi, conventionally at:

/System/Library/CoreServices/boot.efi

A BIOS/CSM path is different. Historical Intel Mac firmware used an Apple-specific EFI component to start BIOS-based operating systems; this should not be treated as a generic method for executing Apple's EFI loader from a PC BIOS.

HFS+ stores its volume header 1024 bytes from the start of the volume. The catalog is a B-tree. Catalog records identify files and directories using a parent directory ID and a Unicode name; file records include data-fork metadata. The first eight extents are stored in the fork record, with further extents in the extents-overflow file.

## Release investigation matrix

| Release | Key investigation | Required QBoot validation |
|---|---|---|
| 10.4 Tiger (Intel) | Original Intel Mac EFI generation; installer media and loader behavior differ from later releases | Locate boot.efi; validate EFI image format and machine type; test on a supported Intel Mac model |
| 10.5 Leopard (Intel) | Intel EFI startup and model-specific loader behavior | Validate boot.efi load and handoff; record kernel architecture and firmware details |
| 10.6 Snow Leopard | Mixed 32/64-bit kernel ecosystem | Test loader and kernel handoff separately for supported kernel modes |
| 10.7 Lion | Installer and Recovery volume discovery become important | Enumerate base and Recovery volumes; validate loader selection and handoff |
| 10.8 Mountain Lion | Later EFI and boot-cache behavior | Validate boot.efi, boot cache and kernel handoff |
| 10.9 Mavericks | Later classic Intel release in this phase | Validate installer, Recovery and installed-system paths independently |

This table is a test plan, not a statement that the current implementation supports these releases. Actual requirements must be filled from legally obtained media and recorded test runs.

## Partition discovery boundary\n\nThe portable partition core validates the primary GPT header checksum and full partition-array checksum before exposing entries. It recognizes the Apple_HFS partition type GUID and legacy MBR type 0xAF. Backup GPT recovery, extended MBR/logical partitions and firmware-device integration remain future work.\n\n## Implemented parser boundary

The current portable reader is read-only. It:
1. Validates an HFS+ or HFSX volume header and allocation geometry.
2. Reads the catalog B-tree header and follows linked leaf nodes.
3. Locates the exact ASCII path /System/Library/CoreServices/boot.efi.
4. Exposes the file's data fork through the first eight extents.

It does not yet read extents-overflow records, fully implement Apple's Unicode case-folding rules, handle HFS wrappers, replay journals, detect APFS, mount live firmware devices or execute the discovered EFI image.

## Release acceptance checklist

For every release and every hardware class, capture:
- Exact product release, build number and media source.
- Exact Mac model or PC motherboard, CPU and chipset.
- Firmware mode/version and boot policy.
- Partition table, filesystem and volume layout.
- boot.efi path, PE/COFF machine type and image validation result.
- Whether firmware loaded the image, whether it returned, and the last visible boot milestone.
- Kernel architecture, required CPU features and failure logs.
- Separate results for installed system, installer and Recovery.

A synthetic test image proves parser behavior only. It cannot substitute for testing Apple's bootloader, operating-system licensing requirements or physical Intel Mac firmware.
