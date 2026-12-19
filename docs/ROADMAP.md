# Development Roadmap

## Phase 1 — Foundation

**Goal:** establish reliable firmware entry paths and a minimal boot manager shell.

- [ ] Define supported firmware environments and toolchains.
- [ ] Prototype a Legacy BIOS 16-bit bootstrap with a documented entry contract.
- [ ] Prototype UEFI IA32 and UEFI x86_64 applications.
- [ ] Detect CPU identity and features without executing unsupported instructions.
- [ ] Define memory-map and boot-device abstractions.
- [ ] Implement a keyboard-operable text menu.
- [ ] Define safe chainload and handoff interfaces.
- [ ] Add host tests, QEMU tests and artifact inspection to CI.
- [ ] Record results by firmware, CPU generation and test environment.

**Exit criteria:** repeatable boot into the QBoot menu on documented BIOS and UEFI targets, safe fallback behavior and no unsupported instruction execution in early boot.

## Phase 2 — Classic Intel Mac OS X

**Goal:** investigate Intel releases of Mac OS X 10.4–10.9.

- [ ] Build a release-by-release boot requirements matrix.
- [ ] Study historical Apple EFI and BIOS-era boot behavior.
- [ ] Prototype HFS+ discovery and read-only access.
- [ ] Validate version-specific boot handoff paths.
- [ ] Test with legally obtained media on suitable hardware or VMs.
- [ ] Document model-specific limitations.

**Exit criteria:** version-specific test evidence. Detection or successful handoff must not be described as a fully working OS boot.

## Phase 3 — Later Intel macOS

**Goal:** expand validated support for later Intel macOS releases.

- [ ] Research release-specific boot and kernel requirements.
- [ ] Investigate APFS container and volume discovery.
- [ ] Define ACPI, SMBIOS and NVRAM integration boundaries.
- [ ] Investigate extension-loading integration and security implications.
- [ ] Test Intel PC and Intel Mac targets separately.
- [ ] Maintain a verified compatibility matrix.

**Exit criteria:** repeatable, documented boot tests for every claimed OS/firmware/hardware combination.

## Phase 4 — Independent product

**Goal:** deliver a polished and maintainable boot manager.

- [ ] Finalize independent configuration format.
- [ ] Deliver minimal graphical UI and text fallback.
- [ ] Add boot-entry discovery and clear error reporting.
- [ ] Add configuration validation and QBoot-config backup/restore.
- [ ] Add themes and optional lightweight effects.
- [ ] Complete security review, documentation and release process.
- [ ] Document safe installation and uninstallation.

**Exit criteria:** release-quality artifacts, reproducible CI, documented compatibility and no dependency on OpenCore as the product core.

## Out of scope for the initial four phases

- General-purpose OS, desktop, PE or recovery suite.
- Guaranteeing every x86 CPU can run every macOS release.
- Bypassing Apple security mechanisms or signature enforcement.
- Native Apple Silicon boot replacement without a separate feasibility/security review.
- PowerPC support in the initial x86 project.
