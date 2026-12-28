#!/usr/bin/env python3
"""Take the builder's home folder out of finished programs.

  neutral_paths.py FILE...          replace it by a neutral path of the same length
  neutral_paths.py --check FILE...  only fail if it is there

Compilers store source paths for error messages. They name the person who built the
release. The length does not change, so nothing else in the program moves.
Run it before a file is hashed or signed.
"""
import os
import sys

args = sys.argv[1:]
check = args[:1] == ["--check"]
home = os.path.expanduser("~").rstrip("/").encode()
if len(home) < 4:
    sys.exit(f"unusable home folder: {home!r}")
neutral = b"/home/builder".ljust(len(home), b"_")[: len(home)]
found = 0
for path in args[check:]:
    with open(path, "rb") as f:
        data = f.read()
    n = data.count(home)
    if n and check:
        print(f"{path}: names the builder's home folder {n} times", file=sys.stderr)
        found = 1
    elif n:
        with open(path, "r+b") as f:
            f.write(data.replace(home, neutral))
        print(f"{os.path.basename(path)}: {n} build paths made neutral")
sys.exit(found)
