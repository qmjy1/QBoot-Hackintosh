#!/usr/bin/env python3
"""Validate required files in the initial QBoot repository scaffold."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
REQUIRED = (
    "README.md", "CONTRIBUTING.md", "Makefile",
    "docs/ROADMAP.md", "docs/ARCHITECTURE.md",
    "docs/COMPATIBILITY.md", "docs/UI-DESIGN.md",
)
missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
if missing:
    print("FAIL: missing required files:")
    for name in missing:
        print(f"  - {name}")
    sys.exit(1)
print(f"PASS: {len(REQUIRED)} required scaffold files present")
