# Architecture

## Product boundary

QBoot-Hackintosh is a boot manager. It discovers boot choices, presents selection, loads required boot components and transfers control. It is not an operating system or maintenance environment.

## Firmware entry

### Legacy BIOS

- BIOS loads the first sector at physical address 0x7C00 and supplies the boot drive in DL.
- Stage 1 keeps its instructions within the original 8086 instruction set, initializes a known real-mode stack, saves DL, and loads eight sectors beginning at LBA 1 to physical address 0x8000.
- INT 13h Extensions (EDD) is preferred. CHS fallback is restricted to floppy-class drives; a hard disk without EDD fails closed rather than relying on guessed geometry.
- Stage 2 remains in real mode. A FLAGS-based guard precedes 386-specific instructions. CPUID is used only after checking EFLAGS.ID.
- Stage 2 records up to 32 E820 entries at 0x5000; INT 12h is the fallback for older BIOS environments. MBR and GPT primary signatures are recognized, but partition entries are not yet enumerated.
- The real-mode menu is diagnostic only. No partition boot sector is executed.

### UEFI

- IA32 and x86_64 applications are compiled as separate PE/COFF EFI applications.
- The prototype uses UEFI text input/output and enumerates handles that expose Block I/O.
- UEFI filesystem protocols, HFS+ integration, LoadImage/StartImage and ExitBootServices handoff are not implemented yet.
- Building a valid EFI application is not evidence that a specific firmware can execute it.

## Portable core

### Partition tables

The partition module parses MBR primary entries and primary GPT tables through a read-only byte-range callback. GPT header CRC and the complete partition-entry-array CRC are validated before any entry is exposed. Apple_HFS GPT GUID and legacy MBR type 0xAF are recognized. The module is host-tested but is not yet wired to BIOS/UEFI live disk adapters; backup GPT headers and extended MBR/logical partitions are not handled.

The HFS+ reader is independent of firmware. Its storage contract is a read-only byte-range callback, allowing later adapters to use BIOS EDD, UEFI Block I/O or host test images.

The reader currently:
- Validates HFS+ (H+) and HFSX (HX) volume signatures, allocation block size and volume bounds.
- Reads the catalog B-tree header and walks its linked leaf nodes.
- Finds the exact ASCII path /System/Library/CoreServices/boot.efi.
- Reads the file data fork through the first eight extents.

It currently returns QBOOT_HFS_E_UNSUPPORTED when a required fork depends on extents-overflow records. Full HFS+ Unicode case-folding, HFS wrapper traversal, journal replay, APFS and live firmware block-device integration are not implemented. No volume is modified.

## CPU compatibility policy

The earliest BIOS sector uses 8086-compatible instructions. Later CPU-specific instructions are guarded by a real-mode FLAGS probe; CPUID is checked through EFLAGS.ID before executing it. These are code-level safeguards, not verified support for physical 8086/286/386/486 systems. The BIOS E820 interface itself is a later firmware service and is not expected on early 8086-era BIOS implementations.

A CPU that can run QBoot may still be unable to run a selected macOS kernel. Kernel architecture, required CPU features and firmware support are separate compatibility dimensions.

## Classic Intel Mac OS X boot path

The normal Intel Mac path uses EFI to locate and launch Apple's boot.efi, conventionally at /System/Library/CoreServices/boot.efi. Historical Apple BIOS/CSM compatibility behavior is a different route and is not equivalent to directly executing the EFI loader from a generic PC BIOS. QBoot must not conflate a BIOS chainload with an EFI boot.efi handoff.

HFS+ volume discovery, the presence of boot.efi, successful EFI image loading, successful handoff and a usable macOS boot are separate milestones.

## Compatibility terminology

- **Detected:** a disk, partition or OS candidate was identified.
- **Loadable:** required files were read and validated.
- **Handoff tested:** control transferred to the next boot component.
- **Boot tested:** the OS reached a defined milestone.
- **Working:** the OS reached a documented usable state on stated hardware.

These terms must not be conflated.
