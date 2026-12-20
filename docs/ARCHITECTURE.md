# Architecture

## Product boundary

QBoot-Hackintosh is a boot manager. It discovers boot choices, presents selection, loads required boot components and transfers control. It is not an operating system or maintenance environment.

## Firmware entry

### Legacy BIOS

- BIOS loads the first sector at physical address 0x7C00 and supplies the boot drive in DL.
- Stage 1 stays within the original 8086 instruction set, initializes a real-mode stack, saves DL, and loads sixteen sectors beginning at LBA 1 to physical address 0x8000. It reports EDD-unavailable, EDD-read and floppy CHS-read failures with stable codes and BIOS drive/AH context.
- INT 13h Extensions (EDD) is preferred. CHS fallback is limited to floppy-class drives; hard disks without EDD fail closed rather than using guessed geometry.
- Stage 2 stays in real mode. A FLAGS-based guard precedes 386-specific instructions. CPUID executes only after checking EFLAGS.ID.
- Stage 2 records up to 32 E820 entries at 0x5000, with INT 12h as the early-BIOS fallback. On 386+ EDD hard disks it reads the MBR, enumerates up to four menu entries across primary and EBR logical partitions, skips extended containers, and offers numbered chainload choices. EBR traversal is bounded to 32 distinct records and checks cycle/container bounds.
- A selected partition's first sector is read to 0x7C00, its 0x55AA signature is checked, and control is transferred with the original drive number in DL. QEMU tests this with a dedicated VBR marker.
- This layout reserves LBA 1-16 for Stage 2, so it is not a GPT BIOS layout: LBA 1 is the GPT primary header. The BIOS path is MBR-only. GPT is handled through UEFI. EBR logical partitions are supported for BIOS chainloading, within the bounded traversal and four-entry menu limits.

### UEFI IA32 and x86_64

- IA32 and x86_64 are separate freestanding PE/COFF EFI applications.
- The application first queries GetMemoryMap for a read-only summary of descriptor count and conventional memory, frees its temporary buffer, and continues without ExitBootServices. It then enumerates Block I/O handles. The adapter reads logical blocks through an aligned bounded scratch buffer.
- The portable partition parser validates primary or backup GPT headers and the complete partition-entry-array CRC, rejects overlapping GPT/MBR ranges, or enumerates primary MBR and bounded EBR logical entries. It recognizes Apple_HFS GPT GUIDs and legacy MBR type 0xAF. Block sizes from 512 bytes through 4 KiB are handled using power-of-two shifts and bounded byte offsets.
- Apple_HFS partition candidates are passed to the read-only HFS+ reader. The menu lists volumes where the expected CoreServices/boot.efi path is found.
- Selecting a candidate reads the data fork into an EFI pool and validates the PE/COFF image before handoff. The validator checks the matching firmware machine (IA32 or x86_64), PE32/PE32+ optional-header type, EFI Application subsystem, image/header bounds, section alignment/ranges/overlap and that the entry point is backed by an executable section.
- QBoot constructs a source volume Device Path (GPT or MBR Hard Drive node plus FilePath node), passes it with the in-memory image buffer to LoadImage, and checks the returned Loaded Image parent/device/file-path context and Loaded Image Device Path protocol before StartImage.
- OVMF/QEMU executes the production Device Path builder for synthetic GPT and MBR values, checks explicit rejection of unsupported MBR logical-partition numbering, resolves a test path through LocateDevicePath, validates a separately built child EFI image using the production PE validator, and then loads/starts that child EFI app. This test runs under both x86_64 OVMF with an x86_64 child and IA32 OVMF with an IA32 child; each architecture also verifies rejection of the opposite PE machine type and exercises the no-entry menu/keyboard quit path. This validates generic UEFI behavior, not Apple boot.efi compatibility; Apple firmware variables and Apple-specific loader expectations remain unverified.
- QBoot retains Boot Services for the child EFI application handoff. It does not directly enter a macOS kernel or implement an ExitBootServices kernel handoff.

## Portable core

### Partition tables

The partition module parses primary MBR entries, EBR logical chains (types 0x05/0x0F/0x85) and GPT tables through a read-only byte-range callback. EBR traversal is bounded to 32 records and detects loops, invalid links, out-of-range entries and overlaps. GPT primary and backup headers and the complete entry-array CRC are checked; a valid backup table can recover discovery when the primary header is damaged. Overlapping partitions and zero unique GPT GUIDs are rejected. Logical block sizes from 512 bytes to 4 KiB are supported. This portable parser is connected to UEFI Block I/O. BIOS Stage 2 has an independent bounded EBR traversal and can list/chainload primary and logical MBR entries, with a four-entry menu cap.

### HFS+ / HFSX

The HFS+ reader is firmware-independent. Its storage contract is a read-only byte-range callback.

It currently:
- Recognizes an HFS MDB (`0x4244`) wrapper and locates a contiguous embedded HFS+ volume using `drAlBlSt`, `drAlBlkSiz`, `drEmbedSigWord` and `drEmbedExtent`; validates wrapper allocation geometry and embedded extent against the outer partition before switching to the inner volume offset.
- Validates HFS+ version 4 and HFSX version 5 volume headers, allocation block size and volume bounds.
- Reads the catalog and extents-overflow B-tree headers and follows linked leaf nodes.
- Locates /System/Library/CoreServices/boot.efi with Unicode 3.2 canonical decomposition and TN1150 case folding for HFS+; HFSX binary names remain case-sensitive and retain ignorable code points.
- Bootstraps the ExtentsFile from inline extents, resolves reachable file-ID 3 overflow records, and validates the complete leaf chain; then resolves matching overflow records for the CatalogFile and selected boot.efi data fork. Each fork is bounded to 64 extents.
- Reads file data across inline and overflow extents through the read-only byte-range callback.

Alternate volume-header recovery: if the primary HFS+ volume header has an unsupported signature/version or invalid block geometry, QBoot checks the Alternate Volume Header at `volume_offset + available_length - 1024`. The alternate is accepted only when its HFS+/HFSX identity is valid and `blockSize * totalBlocks` exactly equals the candidate volume extent length. This deliberately refuses volumes with unaccounted trailing padding rather than guessing the alternate-header location. A recognizable primary header marked inconsistent or journaled-but-not-cleanly-unmounted is authoritative and cannot be bypassed by an older alternate copy.

Journal safety: the selected volume header's journaled, cleanly-unmounted and inconsistent flags are recorded. A journaled volume is scanned only when marked cleanly unmounted; dirty journaled or inconsistent volumes return an unsupported result. QBoot never replays the journal or writes to the volume.

Not yet implemented: full ordered B-tree index collation/search, non-HFS+ wrapper embedded types, journal replay, APFS, and a live BIOS HFS+ block-device adapter. Unicode 3.2 path-name normalization and TN1150 comparison are implemented, but genuine Apple volumes remain untested. The ExtentsFile fork is bootstrapped from its inline extents, then extended only through validated file-ID 3 overflow records that are reachable in already mapped leaf nodes. If the next required node is not safely readable, the volume is refused as unsupported. Catalog scratch storage is static, so this parser is single-threaded and non-reentrant.

## CPU compatibility

The earliest BIOS sector uses 8086-compatible instructions. Later instructions are guarded by a real-mode FLAGS probe; CPUID is checked through EFLAGS.ID before execution. These are code-level safeguards, not proof of operation on physical 8086/286/386/486 hardware. EDD and E820 are later BIOS services and are not expected on all early BIOS implementations.

A CPU that can run QBoot may still be unable to run a selected macOS kernel. The firmware path, kernel architecture, CPU feature requirements and drivers must be assessed independently for each OS release.

## Classic Intel Mac OS X path

The native Intel Mac path uses EFI to locate and launch Apple's boot.efi, commonly at /System/Library/CoreServices/boot.efi. Historical Apple BIOS/CSM compatibility is a different route; generic PC BIOS cannot directly execute an EFI image. QBoot must not conflate BIOS MBR chainloading with EFI boot.efi handoff.

Finding an HFS+ volume, finding boot.efi, validating its PE/COFF image, firmware LoadImage, successful StartImage handoff and a usable OS boot are separate milestones. Passing QBoot's PE structural checks does not prove that a particular Apple boot.efi release is compatible with the selected firmware.

## Compatibility terminology

- **Detected:** a disk, partition or OS candidate was identified.
- **Loadable:** required files were read and structurally validated.
- **Handoff tested:** control transferred to the next boot component on a stated firmware.
- **Boot tested:** the OS reached a defined boot milestone.
- **Working:** the OS reached a documented usable state on stated hardware.

These terms must not be conflated.

## Boot diagnostics

Every boot operation must report a structured stage and operation result. Failures identify the exact stage, affected boot entry/device/file/profile/component, raw firmware or internal status, observed evidence, cause confidence and safe next steps. The diagnostic system distinguishes confirmed, probable and unknown causes; it never turns an unobserved post-handoff OS failure into a fabricated QBoot diagnosis. A mandatory component or known conflict stops the launch before handoff. Diagnostics are bounded, versioned, privacy-conscious and available through graphical, text or serial fallback where supported. See [BOOT-DIAGNOSTICS.md](BOOT-DIAGNOSTICS.md).

## Hardware profiles and component resolution

QBoot uses one centralized component catalog and a versioned hardware-profile database. The catalog stores each component once; profiles reference component IDs and compatible versions instead of carrying duplicate files for every motherboard. A profile can describe the SMBIOS policy, ACPI changes, device properties, boot arguments and driver/component requirements for a specific system or board revision.

For each boot target, the matcher selects exactly one effective machine profile. A generic base and narrowly scoped device overlays may be composed only when their match conditions are satisfied. Competing board profiles are never merged. The component resolver then validates dependencies, architecture/firmware/OS compatibility, exclusive device ownership, declared conflicts and ACPI/property collisions before loading anything.

If multiple candidates tie or components conflict, QBoot must stop automatic assembly and report the conflict; it must not pick a winner based on file order. Unknown hardware falls back to a conservative generic profile. The selected profile, components and match reasons are shown to the user. Matching and resolution are read-only and cannot run arbitrary profile scripts or silently write disks/NVRAM.

Only components with clear redistribution rights are bundled. Other components are represented by manifests containing their official source, version, hash and licensing metadata. See [HARDWARE-PROFILES.md](HARDWARE-PROFILES.md) and [COMPONENT-CATALOG.md](COMPONENT-CATALOG.md).
