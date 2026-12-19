#!/usr/bin/env python3
"""Compile and run host-side tests for portable boot-manager components."""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    compiler = shutil.which("cc") or shutil.which("clang")
    if not compiler:
        print("ERROR: a C compiler (cc or clang) is required", file=sys.stderr)
        return 2
    output = ROOT / "build" / "test-hfsplus"
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined",
        str(ROOT / "core" / "hfsplus.c"),
        str(ROOT / "tests" / "test_hfsplus.c"),
        "-o", str(output),
    ]
    print("+", " ".join(command))
    subprocess.run(command, cwd=ROOT, check=True)
    subprocess.run([str(output)], cwd=ROOT, check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
