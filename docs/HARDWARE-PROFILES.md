# Hardware Profile Database

## Purpose

QBoot should ship with a growing, versioned database of verified hardware profiles. The goal is to identify the computer and motherboard as accurately as possible, then select the closest known-good macOS boot configuration automatically.

A profile is a configuration record for a hardware family or exact board revision. It is not a separate copy of the QBoot executable and does not imply that every board needs a unique bootloader binary.

## Identification data

A profile may match on multiple independent identifiers:

- System manufacturer, product name and product version from SMBIOS/DMI.
- Baseboard manufacturer, product name, version and asset identifiers from SMBIOS/DMI.
- BIOS/UEFI vendor, version and release date.
- PCI vendor/device/subsystem IDs for the chipset, storage controller, USB controllers, network and graphics devices.
- ACPI OEM ID, OEM table ID and relevant device paths.
- CPU vendor, family, model, stepping and required instruction features.
- Firmware mode, boot mode and relevant platform capabilities.

Names alone are not sufficient. Prefer stable numeric IDs and exact DMI identifiers, with aliases for known firmware spelling differences. Record board revisions separately whenever they change hardware behavior or require different settings.

## Match and fallback policy

1. Collect hardware identifiers without modifying firmware or NVRAM.
2. Rank candidate profiles by exact system model and board revision, then exact board identity, then subsystem/chipset and device IDs.
3. Require all declared mandatory identifiers to match. Optional identifiers may increase confidence but must not turn a known mismatch into a match.
4. If multiple profiles tie or required identifiers conflict, do not silently choose one. Show the ambiguity and let the user select a profile or use the generic configuration.
5. If no verified profile matches, use a conservative generic profile and expose the unmatched hardware report.
6. Never apply a profile marked experimental or unsupported automatically unless the user explicitly enables it.
7. Every profile must declare its supported QBoot profile-schema version, target firmware mode and tested OS releases.

## Profile contents

A profile can provide or reference:

- SMBIOS identity policy and model-specific values.
- ACPI table additions, patches and quirks, each with explicit match conditions.
- Device properties keyed by PCI/ACPI path.
- Boot arguments and kernel/firmware quirks.
- Component catalog IDs and compatible version ranges.
- Kext or driver manifests, compatibility ranges, hashes and licensing/source metadata.
- Storage, USB, graphics, audio, network and power-management compatibility notes.
- Known limitations, conflicts, required user decisions and rollback behavior.

Profiles must be declarative and validated before use. Do not execute arbitrary scripts from a profile. Do not write to disks, firmware variables or NVRAM as a side effect of profile matching.

## One machine, one effective profile

For each selected boot target, QBoot must resolve exactly one effective hardware profile. A generic base profile may be combined with one exact system/board profile and narrowly scoped device overlays, but two competing motherboard profiles must never be merged.

The selected profile owns the machine-level configuration. Device overlays can contribute only to the specific hardware IDs or ACPI paths they match. If two overlays claim an exclusive device role, or their ACPI/device-property changes collide, the resolver must reject the combination before loading components.

The same boot medium may contain profiles for many different computers. Only the profile matching the computer currently running QBoot is selected for that boot target; other profiles remain inactive. The selection must be deterministic and visible in diagnostics.

## Repository organization

The planned repository layout is:

```text
profiles/
  index.json
  schema/
    hardware-profile.schema.json
  vendors/
    <vendor>/
      <board-or-system-model>/
        <revision>/
          profile.json
          README.md
          acpi/
          device-properties/
          manifests/
```

The index is a searchable catalog. Each profile has its own evidence and revision history. Shared components are referenced by catalog ID rather than copied into each board directory. See [COMPONENT-CATALOG.md](COMPONENT-CATALOG.md).

## Evidence and maintenance

Every profile must include:

- Manufacturer, exact board/system model and board revision when known.
- Hardware identifiers used for matching.
- BIOS/UEFI vendor and tested firmware versions.
- CPU and relevant PCI device inventory.
- macOS version/build and installation type tested.
- QBoot version/commit and profile revision.
- Test machine or VM details and a clear result: detected, configuration loaded, EFI handoff tested, OS booted, or usable.
- Known issues, required settings, contributors and source/licensing information.

A profile must never be labelled verified merely because its identifiers were added to the database. Verification requires reproducible testing on the stated hardware and OS release. Changes to ACPI, SMBIOS, device properties or component manifests require review and regression testing.

## Bundled files and licensing

QBoot should bundle its own profile data, configuration fragments and original tools whenever licensing permits. Third-party drivers, kexts, firmware blobs and Apple components must not be copied into the repository without clear redistribution rights. Where redistribution is not permitted, store a manifest with the official source, version, hash and installation instructions; let users provide their own lawful copy.

QBoot must not redistribute Apple's proprietary `boot.efi`, macOS system files or firmware. A profile describes how to locate and configure a user's existing, legally obtained installation; it is not an OS image.

## Acceptance criteria

- A documented, versioned profile schema and index exist.
- Each contributed motherboard model and materially different board revision has a separate, traceable record.
- Exact-match, ambiguous-match and generic-fallback behavior have automated tests.
- Exactly one effective motherboard profile is selected for each boot target.
- The selected profile, component versions and reasons for the match are visible to the user.
- Conflicting profiles or components are rejected before loading; no silent winner is chosen.
- The database distinguishes tested hardware/OS combinations from untested or experimental records.
