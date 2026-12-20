# Boot Diagnostics and Failure Reporting

## Product requirement

A failed boot must never be presented only as "Boot failed" or an unexplained hexadecimal status. QBoot must tell the user where the failure occurred, what failed, why it failed, what was affected, and what safe action is available.

The system must distinguish a confirmed root cause from a probable explanation or an unknown cause. It must never invent certainty from a generic firmware error.

## Required diagnostic record

Every failure should create a structured record with:

- Stable QBoot diagnostic ID and severity.
- Stage, operation and sequence number.
- Selected boot entry, firmware mode and architecture.
- Relevant disk/partition/device identifiers, avoiding secrets and unnecessary serial numbers.
- Profile ID/revision and component IDs/versions involved.
- Raw firmware/EFI status or internal error code, if available.
- Human-readable summary, detailed explanation and observed evidence.
- Cause classification: confirmed, probable, unknown or unsupported.
- Safe recommended next steps.
- Whether retry, another boot entry or generic fallback is safe.

Records must be bounded, versioned and exportable. Never log passwords, private keys or user file contents. Do not write logs to the boot disk unless the user explicitly chooses an export destination; use memory/serial/debug output by default where available.

## Diagnostic stages

Cover at least:

1. Firmware entry and boot-device discovery.
2. CPU and firmware capability checks.
3. Memory-map discovery and allocation.
4. Disk/controller discovery and block I/O.
5. Partition table parsing and validation.
6. Filesystem and volume discovery.
7. OS loader discovery and file reading.
8. Loader image validation and architecture compatibility.
9. Hardware profile matching and component resolution.
10. Driver/component loading and device ownership.
11. ACPI/SMBIOS/device-property preparation.
12. EFI LoadImage/StartImage or BIOS chainload handoff.
13. OS boot milestones, when observable.

If QBoot loses control after handoff and cannot observe the OS failure, it must say: "QBoot handed off control; the subsequent failure was not observable by QBoot." Do not claim a root cause without OS evidence or a captured log.

## Implemented BIOS Stage 1 load diagnostics

Stage 1 now distinguishes failures before control reaches Stage 2. The stable codes are emitted with the common prefix `QBOOT_ERROR=`:

- `QBD-BIOS-S1-EDD-0001`: EDD is unavailable or its capability signature/features are invalid on a hard-disk boot. The BIOS drive number is reported.
- `QBD-BIOS-S1-EDD-READ-0002`: EDD exists, but its multi-sector Stage 2 read failed. The BIOS drive and raw `AH` status are reported. CI exercises this with a truncated raw hard-disk image.
- `QBD-BIOS-S1-CHS-READ-0003`: the floppy CHS fallback failed. The BIOS drive and raw `AH` status are reported.

A successful floppy CHS fallback remains a supported path; an unsuccessful fallback reports the CHS error rather than the earlier EDD attempt. QEMU builds a test-only Stage 1 variant that skips EDD detection and injects an impossible CHS address on a standard 1.44 MiB floppy to verify the BIOS CHS read-failure report. Stage 1 still preserves the MBR partition-table region and uses only 8086-compatible instructions.

## Implemented BIOS MBR discovery diagnostics

The BIOS Stage 2 MBR probe distinguishes:

- `QBD-BIOS-MBR-EDD-0001`: INT 13h Extensions are unavailable for the selected BIOS drive; the BIOS status byte is shown.
- `QBD-BIOS-MBR-READ-0002`: EDD is present, but the sector-zero read failed; the raw BIOS `AH` status is shown.
- `QBD-BIOS-MBR-SIGNATURE-0003`: sector zero was read, but the final signature word is not `0xAA55`; expected and observed words are shown.
- `QBD-BIOS-GPT-UNSUPPORTED-0004`: a protective GPT entry was found; the BIOS MBR path does not parse GPT and directs the user to UEFI.

Each error identifies the BIOS drive. A failed probe stops partition discovery without fabricating entries or transferring control.

## Implemented BIOS EBR discovery diagnostics

The BIOS Stage 2 EBR scanner reports why logical-partition discovery stopped. Each diagnostic identifies the BIOS drive and the affected EBR LBA:

- `QBD-BIOS-EBR-READ-0001`: BIOS could not read the next EBR; the raw `AH` status is included.
- `QBD-BIOS-EBR-SIGNATURE-0002`: the EBR was read but did not end with `0xAA55`; expected and observed words are shown.
- `QBD-BIOS-EBR-CYCLE-0003`: a previously visited EBR was encountered again.
- `QBD-BIOS-EBR-LINK-0004`: a link entry is malformed or points outside its extended partition; the computed target LBA is shown when available.
- `QBD-BIOS-EBR-ENTRY-0005`: the logical partition entry has an unsupported type, invalid status or out-of-container bounds.
- `QBD-BIOS-EBR-LIMIT-0006`: traversal reached its 32-record safety limit. QEMU verifies a chain of 32 empty-data EBRs whose valid in-container 33rd target is reported, then left unread.
- `QBW-BIOS-EBR-MENU-CAPACITY-0001`: the BIOS menu reached its four-entry limit; later logical partitions were not scanned.

Previously discovered valid partitions remain available when a later EBR fails. The scanner stops at the malformed or inaccessible record and does not invent entries beyond it.

## Implemented BIOS chainload diagnostics

The BIOS Stage 2 chainloader distinguishes two failures and preserves the affected disk/partition context:

- `QBD-BIOS-CHAINLOAD-READ-0001`: INT 13h Extensions (`AH=42h`) could not read the selected partition's boot sector. The diagnostic includes the BIOS drive number, actual MBR partition number (including logical partitions), and raw BIOS `AH` status byte. The read failure is confirmed; the underlying media, controller or firmware cause may remain unknown.
- `QBD-BIOS-CHAINLOAD-SIGNATURE-0002`: the sector was read, but its final signature word was not `0xAA55`. The diagnostic includes the BIOS drive, actual MBR partition number, expected signature and observed signature.

Both failures stop before transferring control to the selected partition. QEMU regression coverage checks the invalid-signature path and a deliberately truncated raw disk that makes the selected VBR read fail.

## Implemented UEFI memory-map diagnostics

The loader queries the firmware memory map for informational discovery only. It allocates a temporary `EfiLoaderData` buffer, validates the returned descriptor size/version and sums `EfiConventionalMemory` pages. It frees the temporary buffer and does **not** call `ExitBootServices`, reserve memory, or change firmware state.

Stable failure stages:

- `MEMORY_MAP_SERVICES_UNAVAILABLE`: required Boot Services function pointers are absent.
- `MEMORY_MAP_SIZE_QUERY_FAILED`: the initial `GetMemoryMap` size query did not return the expected buffer-too-small result or a valid descriptor size.
- `MEMORY_MAP_BUFFER_ALLOC_FAILED`: the temporary descriptor buffer could not be allocated.
- `MEMORY_MAP_DESCRIPTOR_INVALID`: descriptor version, size, count or layout is unsupported/invalid.
- `MEMORY_MAP_EMPTY`: the firmware returned no descriptors.
- `MEMORY_MAP_PAGE_TOTAL_OVERFLOW`: summing conventional-memory pages overflowed.
- `MEMORY_MAP_NO_CONVENTIONAL_MEMORY`: no conventional-memory pages were reported.

On success the loader reports descriptor count and conventional memory in MiB. QEMU tests require a non-empty descriptor map and a non-zero conventional-memory total on both IA32 and x86_64 OVMF.

## Implemented UEFI storage-discovery diagnostics

The UEFI discovery path reports the affected disk and partition when an Apple_HFS candidate is rejected. Current stage IDs include:

- `PARTITION_RANGE_INVALID`: candidate byte range is outside the discovered disk.
- `HFS_VOLUME_OPEN_FAILED`: the candidate did not pass HFS+/HFSX volume validation; the numeric HFS status is included.
- `BOOT_FILE_DISCOVERY_FAILED`: the catalog could not locate the expected CoreServices loader; the numeric HFS status is included.
- `BOOT_IMAGE_SIZE_INVALID`: the discovered data fork is empty, too large or not representable by the firmware application.
- `BOOT_IMAGE_HEADER_READ_FAILED`: the loader header could not be read from its HFS+ extents.
- `BOOT_IMAGE_NOT_PE`: the discovered file does not begin with a PE/COFF DOS signature.
- `BOOT_FILE_METADATA_INVALID`: the catalog record lacks required file/fork metadata.

The displayed HFS status is the absolute value of the internal result: 1 = I/O failure, 2 = invalid structure or bounds, 3 = unsupported feature/state, 4 = expected file not found, 5 = not an HFS+/HFSX volume. A disk-level partition scan failure reports the absolute partition-parser status. These codes identify the observed failure class; they do not imply that the disk or macOS installation is irreparably damaged.

## Implemented PE/COFF validation stage codes

The current UEFI loader emits `QBOOT_STAGE=PE_VALIDATION_FAILED`, a stable internal error value in `QBOOT_PE_STATUS`, and the validator stage in `QBOOT_PE_STAGE`. Stage numbers are part of the diagnostic contract and must not be renumbered after release:

| Stage | Meaning |
|---:|---|
| 1 | DOS header and initial image bounds |
| 2 | PE signature and COFF header bounds |
| 3 | COFF machine type, section count and executable-image flags |
| 4 | Optional-header bounds |
| 5 | PE32/PE32+ format and data-directory count |
| 6 | EFI Application subsystem and image geometry |
| 7 | Section-table bounds |
| 8 | Section virtual/raw ranges, alignment and overlap |
| 9 | Executable entry-point coverage |

The status value distinguishes malformed images, architecture/optional-header mismatch and a non-EFI-Application subsystem. A stage identifies where validation stopped; it does not by itself prove why a vendor image is incompatible with a particular firmware.

## Error taxonomy and examples

Each error must have a stable code, such as `QBD-<STAGE>-<NNNN>`, and documented remediation.

- **Firmware / boot device:** no bootable device exposed; UEFI Block I/O unavailable; unsupported firmware architecture.
- **CPU:** required instruction feature missing; CPU architecture incompatible with the selected loader/kernel. Explain that QBoot may run while the chosen macOS release cannot run on that CPU.
- **Memory:** E820/GetMemoryMap unavailable, malformed map or allocation failure; identify the failed operation and retry safety.
- **Partition:** invalid GPT signature, header CRC mismatch, partition-array CRC mismatch, unsupported extended/logical MBR layout, or partition bounds outside the device.
- **Filesystem:** unsupported filesystem, invalid HFS+ volume header, catalog B-tree corruption, unsupported extents-overflow requirement, or read failure at a known offset.
- **Loader:** boot.efi not found, truncated file, unsupported PE/COFF machine type, invalid image, or EFI LoadImage/StartImage error. Include the raw EFI status and operation.
- **Profile:** no verified profile, ambiguous board revision, mandatory hardware ID mismatch, or unsupported schema.
- **Component:** missing dependency, hash mismatch, unsupported version, license/source unavailable, duplicate exclusive provider, device ownership collision, ACPI patch collision, or incompatible architecture/OS.
- **Handoff:** invalid BIOS VBR signature, disk read error, EFI child image rejected, or child loader returned control unexpectedly.

## User-facing presentation

The first screen must be concise and actionable. The detail view provides evidence and raw status. Example (illustrative only; runtime values must come from actual evidence):

**Unable to start: macOS installer**

- **Failed at:** UEFI loader handoff → LoadImage
- **Affected item:** `/System/Library/CoreServices/boot.efi` on the selected HFS+ volume
- **Observed result:** firmware rejected the image; EFI status: `<raw status>`
- **Cause:** not confirmed. The image may require a device path or firmware context that this QBoot build does not yet provide.
- **What still works:** QBoot menu and disk discovery completed.
- **Next step:** try another detected boot entry or export diagnostics. Do not alter the disk automatically.

Provide three levels:
- **Short:** plain-language failure location and next action.
- **Detailed:** exact stage, operation, identifiers, cause confidence and remediation.
- **Technical:** raw status codes, offsets, device paths and bounded trace.

Support localization while preserving stable diagnostic IDs and raw codes. Avoid unexplained acronyms in the short view.

## Safe recovery behavior

- Never silently skip a mandatory component or continue with a known-conflicting configuration.
- Continue after an optional component failure only when the profile explicitly marks it optional and the remaining configuration is validated.
- If the selected profile is ambiguous, stop automatic matching and offer manual selection or generic fallback.
- Do not automatically modify partitions, boot sectors, NVRAM or installed OS files to "repair" a failure.
- Offer retry only when the failure is plausibly transient and retry is safe.
- Preserve the original failure record when a fallback attempt is made; record fallback as a separate attempt.

## Acceptance tests

Inject representative failures at every stage and verify:
- Correct stage and operation are reported.
- Stable diagnostic code and raw status are retained.
- Confirmed vs probable vs unknown cause is represented honestly.
- The affected boot entry and remaining usable paths are stated correctly.
- Recommended actions are safe and relevant.
- No secret data is logged.
- Optional failures continue only when explicitly permitted.
- Mandatory failures and component conflicts stop before handoff.
- Diagnostics remain available when the graphical UI cannot initialize, using text/serial fallback where supported.
- Localized text maps to the same stable diagnostic IDs.
