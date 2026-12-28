#!/usr/bin/env python3
"""Merge pipeline lists into the one shipped with the Android app.

    adb exec-out run-as com.sonic4recomp cat files/ps3recomp_pipeline.cache.list > phone.list
    tools/perf/android_pipeline_seed.py android/app/src/main/assets/pipeline_seed.list phone.list...

The format is described at "pipelines made ahead" in rsx_vulkan_backend.c. The
output is read as well if it exists. Record it again when the shader
decompilers change: until then, entries with old text are only wasted work.
"""
import struct
import sys
from pathlib import Path

HEAD = struct.Struct("<IIIIQ")
MAGIC = 0x32505256


def records(path):
    data, at = path.read_bytes(), 0
    while at + HEAD.size <= len(data):
        magic, kind, size, _, total = HEAD.unpack_from(data, at)
        end = at + HEAD.size + size
        if magic != MAGIC or end > len(data):
            print(f"{path}: stops being readable at byte {at}", file=sys.stderr)
            return
        yield kind, total, data[at:end]
        at = end


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out, seen, count, parts = Path(sys.argv[1]), set(), {1: 0, 2: 0}, []
    for path in ([out] if out.exists() else []) + [Path(p) for p in sys.argv[2:]]:
        for kind, total, record in records(path):
            if total not in seen:
                seen.add(total)
                count[kind] = count.get(kind, 0) + 1
                parts.append(record)
    out.write_bytes(b"".join(parts))
    print(f"{count[1]} shaders and {count[2]} pipelines, {out.stat().st_size} bytes")


if __name__ == "__main__":
    main()
