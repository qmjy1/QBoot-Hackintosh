# Contributing

Read README.md and the architecture and compatibility documents before making changes.

- Keep changes focused on boot-manager responsibilities.
- Do not claim hardware or macOS compatibility without reproducible evidence.
- Preserve text fallback and early-CPU safety.
- Document firmware-specific behavior explicitly.
- Explain CPU and firmware assumptions in every low-level change.
- Include build/test commands and results.
- Identify privileged instructions, mode transitions and memory assumptions.
- Do not execute optional CPU instructions before feature detection.
- Ordinary tests must not modify host boot configuration or firmware variables.

For every imported component, record origin, version, license and local modifications. Verify licensing before copying or distributing code.
