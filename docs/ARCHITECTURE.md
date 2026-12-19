# Architecture

## Product boundary

QBoot-Hackintosh is a boot manager. It discovers boot choices, presents selection, loads required boot components and transfers control. It is not an operating system or maintenance environment.

## Layers

1. **Firmware entry**
   - Legacy BIOS: small 16-bit bootstrap. The current prototype is a single 512-byte boot sector.
   - UEFI IA32 and UEFI x86_64: separate firmware application targets, not implemented yet.
2. **Early platform layer**
   - Establish a known execution mode.
   - Detect CPU features only after checking that detection instructions are supported.
   - Collect firmware memory map and boot-device information.
3. **Core**
   - Configuration parsing, boot-entry model, selection and error handling.
   - Avoid architecture-specific assumptions where possible.
4. **Platform adapters**
   - Firmware-specific services and OS-specific handoff implementations.
   - Keep Intel PC and Intel Mac behavior explicit and testable.
5. **Storage/filesystems**
   - Start with the minimum read-only interfaces needed for boot discovery.
   - Filesystem detection is not equivalent to OS compatibility.
6. **UI**
   - Text UI is mandatory fallback.
   - Graphical UI is optional and never required for boot.
   - Effects must be lightweight and disableable.

## Current BIOS prototype contract

- BIOS loads the first sector at physical address 0x7C00 and supplies the boot drive in DL.
- The prototype initializes a 16-bit real-mode stack and retains the BIOS drive number for diagnostics.
- It writes the same menu text to VGA text mode and COM1 serial output.
- ESC prints diagnostics; R invokes BIOS interrupt INT 19h to restart the boot sequence.
- There is no second stage, disk read, filesystem parser, boot-entry discovery, kernel loader or chainload path yet.
- The assembly source is restricted to 8086-compatible instructions. This is an instruction-set design target, not a claim of tested support on every 8086-era machine or BIOS.

## CPU compatibility policy

The earliest x86 path must not assume protected mode, long mode, CPUID, SSE, SSE2 or AVX before detecting relevant capabilities. If a CPU cannot execute a later stage, fail gracefully with a clear diagnostic. Booting QBoot on an old CPU does not imply that macOS can run on it.

## Architecture targets

- x86 real mode: bootstrap.
- 32-bit x86: intermediate/core target where feasible.
- x86_64: primary modern PC and Intel Mac target.
- UEFI IA32 and x86_64: separate binaries and validation.
- ARM64/Apple Silicon: separate future feasibility study.
- PowerPC: outside initial scope.

## Compatibility terminology

- **Detected:** a disk, partition or OS candidate was identified.
- **Loadable:** required files were read and validated.
- **Handoff tested:** control transferred to the next boot component.
- **Boot tested:** OS reached a defined milestone.
- **Working:** OS reached a documented usable state on stated hardware.

These terms must not be conflated.
