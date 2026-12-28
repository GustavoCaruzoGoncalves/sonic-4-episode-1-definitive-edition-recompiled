#!/usr/bin/env python3
"""Builds launcher/assets/shader-seed.bin, the list of shaders the launcher hands
to the runtime so that the first launch prepares them before the game starts.

Record: play with PS3RECOMP_PREP=record PS3RECOMP_PREP_DIR=<dir> (rsx_prep.h),
then: make-shader-seed.py <dir>/shaders.bin [...] launcher/assets/shader-seed.bin
Record again whenever rsx_vp_decompiler.c or rsx_fp_decompiler.c changes; the
launcher test `shader_seed_matches_the_generators` fails until it is done.
"""
import struct
import sys
import zlib

HEADER = struct.Struct("<4s8I16s32s24s16sQQI")  # PrepFileHeader


def read(path):
    data = open(path, "rb").read()
    head = list(HEADER.unpack_from(data))
    assert head[0] == b"PRE1", path
    offset, records = HEADER.size, {}
    for _ in range(head[2]):
        size = struct.unpack_from("<I", data, offset)[0]
        blob = data[offset + 4:offset + 4 + size]
        assert zlib.crc32(blob) == struct.unpack_from("<I", data, offset + 4 + size)[0], path
        key, topologies = blob[:8], struct.unpack_from("<I", blob, 16)[0]
        if key in records:
            topologies |= struct.unpack_from("<I", records[key], 16)[0]
        records[key] = blob[:16] + struct.pack("<I", topologies) + blob[20:]
        offset += size + 8
    return head, records


def main():
    *sources, out = sys.argv[1:]
    head, records = None, {}
    for source in sources:
        other, more = read(source)
        assert head is None or (head[3:5], head[10]) == (other[3:5], other[10]), source
        head = other
        for key, blob in more.items():
            records.setdefault(key, blob)
    head[2] = len(records)
    head[5:9] = [0, 0, 0, 0]                    # vendor, device, driver, api
    head[9], head[11], head[12] = b"", b"any", b"any"  # GPU, translator, platform
    head[13] = head[14] = head[15] = 0
    head[15] = zlib.crc32(HEADER.pack(*head))
    with open(out, "wb") as f:
        f.write(HEADER.pack(*head))
        for blob in records.values():
            f.write(struct.pack("<I", len(blob)) + blob + struct.pack("<I", zlib.crc32(blob)))
    print(f"{len(records)} pipelines, {out}")


if __name__ == "__main__":
    main()
