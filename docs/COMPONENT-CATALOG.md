# Boot Component Catalog and Conflict Resolution

## Purpose

QBoot should make commonly needed boot components easy to find and use without requiring users to hunt for files and assemble incompatible sets manually. The project will maintain one centralized, versioned catalog of components and let hardware profiles reference the exact components they need.

This is a catalog and controlled assembly system, not a folder of unrelated files and not a promise that every component can legally be redistributed.

## Centralized catalog

The planned layout is:

```text
components/
  index.json
  schema/
    component.schema.json
  providers/
    qboot/
    third-party/
  manifests/
    <component-id>.json
profiles/
  index.json
  vendors/
    <vendor>/<board>/<revision>/profile.json
```

Each component has one canonical ID and versioned manifest. A hardware profile references component IDs and compatible version ranges; it does not carry private duplicate copies of shared components. Components may include QBoot-owned drivers, open-source drivers, ACPI fragments, device-property templates, firmware helpers and other boot-time assets.

A manifest must declare at least:

- Stable component ID, display name, version and manifest/schema version.
- Component type, supported CPU architectures and firmware modes.
- Required OS/macOS version and kernel compatibility range, where applicable.
- Dependencies, capabilities provided, capabilities required and explicit conflicts.
- Device match identifiers such as PCI vendor/device/subsystem IDs or ACPI paths, when relevant.
- Load phase, ordering constraints and whether the component is optional or mandatory.
- SHA-256 (or stronger approved hash), source URL/repository, license identifier and redistribution status.
- Verification status, test hardware/firmware/OS matrix and known limitations.

The catalog must distinguish downloadable references from files actually bundled in the QBoot distribution. A manifest is not proof that a binary is safe or legally redistributable.

## Hardware-specific selection

At boot, QBoot first identifies the current system and selects one effective hardware profile for the selected boot target. The profile can be composed from a generic base, one system/board profile and narrowly scoped device overlays, but the composition must produce one validated effective configuration.

The selection rules are:

1. Prefer exact system model + exact board revision.
2. Otherwise use exact board identity, then verified subsystem/device identifiers.
3. Require every mandatory identifier. Do not match on marketing names alone.
4. Never merge two competing board profiles. If two candidates tie, stop automatic selection and show the ambiguity.
5. Apply device overlays only when their own mandatory device-path/ID conditions match.
6. Unknown hardware uses the generic safe profile; experimental profiles require explicit user selection.
7. The menu and diagnostic report show which profile and component versions were selected and why.

A profile is selected for a particular machine and boot target; it is not globally activated for every machine that happens to be attached to the same boot media.

## No-conflict component resolver

The resolver must build a dependency graph and validate the complete set before loading anything. It must enforce:

- At most one selected provider for an exclusive capability or exclusive device role.
- Explicit `conflicts` declarations and mutually exclusive groups.
- Dependency and version-range satisfaction.
- Compatible architecture, firmware mode and target OS version.
- Device ownership: two components must not both claim the same exclusive device function unless the manifests explicitly declare a supported cooperative arrangement.
- ACPI patch target collisions and duplicate/contradictory device-property keys.
- Duplicate component IDs and duplicate binary hashes under different IDs, subject to review.
- Deterministic ordering for components that have load-order requirements.

If two selected components conflict, QBoot must not guess based on filename, directory order or whichever loads first. It must reject the combination, explain the conflict and offer a known-good alternative or generic fallback. Mandatory-component failure prevents that boot entry from being launched; optional components may be omitted only when the profile explicitly permits it.

The resolver must be deterministic: identical hardware identifiers, profile catalog revision and boot target must produce the same component set and order.

## Bundling and legal distribution

QBoot should bundle original QBoot components and third-party components only when their licenses permit redistribution. For components that cannot be redistributed, keep a manifest with the official source, exact version, cryptographic hash and user-facing acquisition instructions. Do not mirror or silently download proprietary files from unofficial sources.

In particular, QBoot must not bundle Apple's proprietary `boot.efi`, macOS system files or firmware images without explicit redistribution rights. The user must provide a lawful installation/loader source where required. Third-party kexts and firmware blobs also require license-by-license review.

Downloaded or user-provided components must be hash-checked and validated against the manifest before use. A mismatch, missing license metadata or unsupported version must fail closed.

## Diagnostics and safety

Before launch, QBoot should present a concise summary:

- Detected machine and board revision.
- Selected hardware profile and match evidence.
- Selected component IDs and versions.
- Components skipped and why.
- Conflicts or unmet dependencies.
- Whether the combination is verified, experimental or generic.

Profile matching and component resolution must be read-only with respect to disks and firmware variables. No arbitrary profile scripts may execute. No component may silently write NVRAM or modify an installed OS.

## Acceptance criteria

- A versioned component schema and central catalog exist.
- Multiple profiles can reference a shared component without copying it.
- The resolver produces exactly one effective profile per boot target.
- Exact match, revision mismatch, ambiguous profile, dependency failure, duplicate provider, exclusive-device collision, ACPI collision and generic fallback have automated tests.
- Conflicting components are rejected before any component is loaded.
- Resolution order and selected versions are deterministic and visible in diagnostics.
- Bundled/downloadable status, source, hash and redistribution rights are recorded for every component.
- A component is called verified only when the declared hardware, firmware and OS combination has reproducible test evidence.
