#!/usr/bin/env python3
"""
ps3native dependency.py -- ps3recomp adaptation verification for Linux.

This script validates that the vendored ps3recomp checkout is at the correct
revision and applies any platform-specific adaptations.

For Linux, no patches are applied (the upstream ps3recomp builds cleanly on
Linux with GCC/Clang). The script verifies the git pin and confirms the
expected files are present.
"""

import json
import subprocess
import sys
from pathlib import Path


def main():
    script_dir = Path(__file__).parent       # src/ps3native/
    runtime_dir = script_dir.parent.parent   # runtime root (parent of src/)
    ps3recomp_dir = runtime_dir / "external" / "ps3recomp"
    lock_file = runtime_dir / "deps.lock.json"

    # Read the lock file
    try:
        with open(lock_file) as f:
            lock = json.load(f)
    except (FileNotFoundError, json.JSONDecodeError) as e:
        print(f"ERROR: cannot read {lock_file}: {e}", file=sys.stderr)
        sys.exit(1)

    ps3recomp_pin = lock.get("ps3recomp", {}).get("commit")
    if not ps3recomp_pin:
        print("ERROR: no ps3recomp commit pin in deps.lock.json", file=sys.stderr)
        sys.exit(1)

    # Verify the git pin
    git_dir = ps3recomp_dir / ".git"
    if git_dir.exists():
        try:
            actual = subprocess.check_output(
                ["git", "-C", str(ps3recomp_dir), "rev-parse", "HEAD"],
                text=True
            ).strip()
            if actual != ps3recomp_pin:
                print(f"ERROR: ps3recomp commit mismatch: {actual} != {ps3recomp_pin}",
                      file=sys.stderr)
                sys.exit(1)
        except subprocess.CalledProcessError as e:
            print(f"ERROR: git rev-parse failed: {e}", file=sys.stderr)
            sys.exit(1)

    # Verify critical files exist
    required_files = [
        "CMakeLists.txt",
        "include/ps3emu/ps3types.h",
        "runtime/ppu/ppu_loader.cpp",
        "runtime/ppu/ppu_hle.cpp",
        "runtime/spu/spu_dispatch_mt.c",
        "tools/ppu_lifter.py",
        "tools/build_spu_workloads.py",
    ]
    for f in required_files:
        if not (ps3recomp_dir / f).exists():
            print(f"ERROR: missing required file: {ps3recomp_dir / f}", file=sys.stderr)
            sys.exit(1)

    # Check VENDORED.md (indicates vendored copy, not submodule)
    vendored = ps3recomp_dir / "VENDORED.md"
    submodule = ps3recomp_dir / ".git"
    if vendored.exists() and not submodule.exists():
        print("ps3recomp: vendored copy detected (VENDORED.md present)")

    print("ps3recomp adaptation verification passed")
    sys.exit(0)


if __name__ == "__main__":
    main()
