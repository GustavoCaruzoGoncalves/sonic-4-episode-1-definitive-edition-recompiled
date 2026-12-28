#!/usr/bin/env python3
"""Parse the original Sonic 4 trophy pack and exercise the overlay queue."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
if os.name == "nt":
    print("SKIP: the trophy pack fixture uses POSIX linking")
    raise SystemExit(0)
with tempfile.TemporaryDirectory(prefix="trophy-pack-") as tmp:
    binary = Path(tmp) / "test"
    subprocess.run(
        [
            os.environ.get("CC", "cc"),
            "-std=gnu17",
            "-O1",
            "-UNDEBUG",
            "-I" + str(root / "include"),
            "-I" + str(root / "libs/network"),
            str(root / "libs/network/tests/test_trophy_pack.c"),
            str(root / "libs/network/trophy_pack.c"),
            str(root / "libs/network/trophy_overlay.c"),
            str(root / "libs/network/tests/stb_image_impl.c"),
            "-lm",
            "-o",
            str(binary),
        ],
        check=True,
    )
    result = subprocess.run([str(binary)], timeout=30, capture_output=True, text=True)
    print(result.stdout.strip())
    if result.returncode:
        print(result.stderr[-2000:])
        raise SystemExit("test_trophy_pack failed")
