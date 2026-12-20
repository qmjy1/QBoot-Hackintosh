# Phase 2 — Classic Intel Mac OS X Boot Investigation

## Common boot-chain facts

On Intel Macs, the native firmware path is EFI loading Apple's boot.efi, commonly at:

/System/Library/CoreServices/boot.efi

A BIOS/CSM boot route is different. Historical Apple firmware included a compatibility path for BIOS-mode operating systems. It should not be treated as a generic way to execute Apple's EFI loader from a PC BIOS.

HFS+ stores the volume header 1024 bytes from the start of the volume. The catalog is a B-tree. Catalog keys contain a parent directory ID and a Unicode name; file records include data-fork metadata. Each ForkData record stores up to eight inline extents; further extents are described by the extents-overflow B-tree.

## Release investigation matrix

| Release | Key investigation | Required QBoot validation |
|---|---|---|
| 10.4 Tiger (Intel) | Early Intel Mac EFI generation and media differences | Find boot.efi; inspect PE machine; test handoff on a supported Mac |
| 10.5 Leopard (Intel) | Intel EFI startup and model-specific loader behavior | Validate firmware LoadImage and StartImage; record model/firmware |
| 10.6 Snow Leopard | 32-bit and 64-bit kernel selection | Test boot.efi and kernel handoff separately for each kernel mode |
| 10.7 Lion | Installer and Recovery layouts | Discover installed, installer and Recovery volumes independently |
| 10.8 Mountain Lion | Boot cache and release-specific loader behavior | Test the loader, cache and kernel handoff |
| 10.9 Mavericks | Latest release in this phase | Test installed, installer and Recovery paths separately |

This is an acceptance plan, not a statement that the current code supports those releases.

## Implemented partition discovery

The portable parser validates primary or backup GPT header checksums and the full partition-entry-array checksum before exposing entries. If the primary GPT header is damaged, a valid backup header/table can be used. It recognizes the Apple_HFS partition type GUID and legacy MBR type 0xAF. It also follows bounded EBR chains for logical MBR partitions, rejects overlapping/out-of-range entries and handles 512-byte through 4-KiB logical blocks. It is connected to UEFI Block I/O. BIOS Stage 2 independently follows a bounded EBR chain and can chainload logical partitions; its menu is capped at four MBR entries.

## Implemented HFS+ parser boundary

The current reader is read-only and supports synthetic HFS+ v4/HFSX v5 volumes. It:
1. Validates the volume header, allocation geometry and volume bounds.
2. Reads the catalog B-tree header and follows linked leaf nodes.
3. Normalizes UTF-8 lookup names with Unicode 3.2 canonical decomposition/order and compares HFS+ names with TN1150 FastUnicodeCompare; HFSX binary mode preserves case and ignorable code points.
4. Resolves matching extents-overflow records for the CatalogFile and the selected boot.efi data fork, bounded to 64 extents per fork.
5. Reads file data across inline and overflow extents through the read-only storage callback.

The ExtentsFile B-tree itself must currently be fully described by its inline extents. The reader recognizes the HFS MDB wrapper layout defined by Apple's TN1150 and resolves the contiguous embedded HFS+ volume using `drAlBlSt`, `drAlBlkSiz` and `drEmbedExtent`; all wrapper and embedded ranges are checked against the enclosing partition. It refuses unknown embedded-volume signatures and never writes to the wrapper. The reader can recover a damaged primary HFS+ volume header from an Alternate Volume Header 1024 bytes before the end of an exactly sized candidate volume extent. It validates signature/version and requires `blockSize * totalBlocks` to match that extent exactly; it does not guess past trailing partition padding. A recognizable primary header marked dirty-journaled or inconsistent is never bypassed by an alternate copy. The reader also records the journaled, cleanly-unmounted and inconsistent flags; it refuses dirty journaled or inconsistent volumes and never replays/writes the journal. The host regression suite additionally runs 1,024 deterministic single-byte metadata mutations through volume open, catalog lookup and (when found) file-header read under ASan/UBSan. This is a crash-safety regression, not a proof of full format conformance. Unicode 3.2 path-name normalization and TN1150 HFS+ comparison are now implemented and covered by synthetic tests. Catalog path discovery still scans validated leaf records rather than using the full B-tree index ordering; real Apple volumes and all OS X 10.4–10.9 releases remain untested. It is single-threaded and uses static catalog scratch storage. APFS is outside Phase 2.

## UEFI launch integration

The UEFI application enumerates Block I/O, parses partitions, scans Apple_HFS candidates and presents a menu for volumes containing boot.efi. On selection, it reads the data fork, validates PE/COFF architecture/subsystem/section boundaries, constructs a GPT/MBR volume Device Path and invokes LoadImage with both the in-memory buffer and source path. It validates the returned Loaded Image context before StartImage.

Under OVMF/QEMU, the production Device Path builder is checked for GPT and MBR Hard Drive node contents, the unsupported MBR logical-partition case is rejected, and the production PE validator accepts the generated x86_64 child EFI while rejecting it as IA32. LocateDevicePath resolves a test volume path, and the separate child EFI application is then loaded and started. This is generic UEFI mechanism validation only. No genuine Apple boot.efi or Intel Mac firmware has been tested; Apple-specific firmware state may still be required.

## Release acceptance checklist

For every release and hardware class, capture:
- Exact product release, build number and media source.
- Exact Mac model or PC motherboard, CPU and chipset.
- Firmware mode/version, Secure Boot status and boot policy.
- Partition table, filesystem and volume layout.
- boot.efi path, PE/COFF machine type and image validation result.
- Whether firmware loaded the image, whether it returned, and the last visible boot milestone.
- Kernel architecture, CPU requirements and complete failure logs.
- Separate results for installed system, installer and Recovery.

Synthetic parser tests and successful PE builds do not substitute for testing genuine Apple volumes, firmware LoadImage/StartImage behavior or physical Intel Mac systems.
