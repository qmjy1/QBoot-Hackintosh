# User Interface Requirements

## Visual direction

Modern, calm and deliberate: restrained typography, generous spacing, clear selection state, dark neutral surfaces and a restrained accent palette. It should look like a purpose-built boot picker, not a desktop environment.

## Requirements

- Show boot choices and essential boot actions only.
- Make the selected entry immediately obvious.
- Keyboard navigation is primary; pointer input is optional.
- Provide concise status and error messages.
- Keep timeout and default-entry behavior understandable.
- Provide text-only fallback on every supported platform.
- Adapt to available display modes without requiring a specific resolution.
- Disable animation, transparency and effects when unavailable or undesirable.
- Never delay boot for decoration.

## Implementation

Separate firmware-independent menu logic from graphics backends. Legacy BIOS text output, UEFI text output and framebuffer rendering are distinct capabilities and must be detected independently.

## Branding

Product name: **QBoot-Hackintosh**

Description: **A minimal, independent macOS boot manager.**

Do not use Apple logos or imply Apple endorsement.
