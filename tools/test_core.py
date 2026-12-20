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
    build_dir = ROOT / "build"
    build_dir.mkdir(parents=True, exist_ok=True)
    suites = (
        (
            "test-hfsplus",
            (ROOT / "core" / "hfsplus.c", ROOT / "core" / "hfsplus_unicode.c"),
            ROOT / "tests" / "test_hfsplus.c",
        ),
        (
            "test-partition",
            (ROOT / "core" / "partition.c",),
            ROOT / "tests" / "test_partition.c",
        ),
        (
            "test-pe",
            (ROOT / "core" / "pe.c",),
            ROOT / "tests" / "test_pe.c",
        ),
    )
    for name, sources, test in suites:
        output = build_dir / name
        command = [
            compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined",
            *(str(source) for source in sources), str(test), "-o", str(output),
        ]
        print("+", " ".join(command))
        subprocess.run(command, cwd=ROOT, check=True)
        subprocess.run([str(output)], cwd=ROOT, check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
