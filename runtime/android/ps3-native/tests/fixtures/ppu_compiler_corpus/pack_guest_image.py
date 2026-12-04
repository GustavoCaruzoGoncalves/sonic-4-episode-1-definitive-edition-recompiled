#!/usr/bin/env python3
"""Pack only PT_LOAD ranges from a compiler-generated ELF for the local harness."""

from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path


MAGIC = b"P3IMG1\0\0"


def parse_int(value: int | str) -> int:
    return int(value, 0) if isinstance(value, str) else int(value)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--elf", required=True, type=Path)
    ap.add_argument("--image-json", required=True, type=Path)
    ap.add_argument("--output", required=True, type=Path)
    args = ap.parse_args()

    image = json.loads(args.image_json.read_text(encoding="utf-8"))
    elf = args.elf.read_bytes()
    segments = []
    for segment in image:
        address = parse_int(segment["vaddr"])
        filesz = parse_int(segment["filesz"])
        memsz = parse_int(segment["memsz"])
        offset = parse_int(segment["file_offset"])
        if filesz > memsz or offset > len(elf) or filesz > len(elf) - offset:
            raise ValueError(f"invalid PT_LOAD extent: {segment}")
        segments.append((address, filesz, memsz, elf[offset : offset + filesz]))

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<I", len(segments)))
        for address, filesz, memsz, data in segments:
            out.write(struct.pack("<III", address, filesz, memsz))
            out.write(data)
    print(f"packed {len(segments)} load segments -> {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
