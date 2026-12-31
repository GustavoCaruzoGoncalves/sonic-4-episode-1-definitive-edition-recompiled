#!/usr/bin/env python3
"""The list of pipelines the packages bring (rsx_vulkan_backend.c, "pipelines made ahead").

  pipeline_list.py alpha IN [IN...] OUT   a list recorded with PS3RECOMP_SUBCHANNEL_OBJECTS=0, or before
                                          that fix: adds each pipeline with the alpha test the game asks for
  pipeline_list.py merge IN [IN...] OUT   one list, in that order, without what the game rewrites itself
  pipeline_list.py cover LIST PLAYED      how much of what a phone noted (ps3recomp_pipeline.cache.list of a
                                          run with PS3RECOMP_VK_PIPELINE_SEED=/none) the list has
"""
import struct
import sys

MAGIC, SHADER, PIPE, PIXEL = 0x32505256, 1, 2, 1
BONES = "[branch] if (("            # vk_eng_skip_bones: the game rewrites the plain text itself


def fnv(data, seed=0):
    h = 0xcbf29ce484222325 ^ seed
    for c in data:
        h = (h ^ c) * 0x100000001b3 & 0xffffffffffffffff
    return h


def plain(pipe):                    # vk_pl_plain
    return pipe[:48] + bytes(16) + pipe[64:]


def read(path):
    data, at, shaders, pipes = open(path, "rb").read(), 0, {}, []
    while at + 24 <= len(data):
        magic, kind, size, _, total = struct.unpack("<IIIIQ", data[at:at + 24])
        body = data[at + 24:at + 24 + size]
        at += 24 + size
        if magic != MAGIC or fnv(body) != total:
            sys.exit(f"{path}: damaged")
        if kind == SHADER:
            shaders[fnv(body[1:-1], body[0])] = (body[0], body[1:-1].decode())
        else:
            pipes.append(plain(body))
    return shaders, list(dict.fromkeys(pipes))


def alpha_tested(text):             # rsx_fp_apply_alpha_test_buffered with GREATER, the one the game uses
    at = text.rindex("    return ")
    end = text.index(";\n}\n", at)
    several = "PSOutput main" in text
    out = "_rsx_out.t0" if several else "_rsx_out"
    return (text[:at] + f"    {'PSOutput' if several else 'float4'} _rsx_out = {text[at + 11:end]};\n"
            "    const float _rsx_alpha_ref = fp_alpha.x;\n"
            f"    if (!({out}.a > _rsx_alpha_ref)) discard;\n    return _rsx_out;\n}}\n")


def alpha(sources, out):
    shaders, pipes, made = {}, [], []
    for s in sources:
        a, b = read(s)
        shaders.update(a)
        pipes += b
    for p in dict.fromkeys(pipes):
        _, text = shaders[struct.unpack("<Q", p[8:16])[0]]
        if "_rsx_alpha_ref" not in text:
            text = alpha_tested(text)
            h = fnv(text.encode(), PIXEL)
            shaders[h] = (PIXEL, text)
            made.append(p[:8] + struct.pack("<Q", h) + p[16:])
        made.append(p)
    write(out, shaders, made)


def merge(sources, out):
    lists = [read(s) for s in sources]
    shaders = {h: t for a, _ in lists for h, t in a.items()}
    # A list of a phone or console leaves out the shaders that the shipped one already had.
    write(out, shaders, [p for _, b in lists for p in b
                         if all(h in shaders and BONES not in shaders[h][1] for h in struct.unpack("<QQ", p[:16]))])


def write(out, shaders, pipes):
    pipes, seen = list(dict.fromkeys(pipes)), set()
    with open(out, "wb") as f:
        def put(kind, body):
            f.write(struct.pack("<IIIIQ", MAGIC, kind, len(body), 0, fnv(body)) + body)
        for p in pipes:
            for h in struct.unpack("<QQ", p[:16]):
                if h not in seen:
                    seen.add(h)
                    put(SHADER, bytes([shaders[h][0]]) + shaders[h][1].encode() + b"\0")
            put(PIPE, p)
    print(f"{len(pipes)} pipelines, {len(seen)} shaders")


def cover(listed, played):
    have, (shaders, need) = set(read(listed)[1]), read(played)
    bones = sum(p not in have and BONES in shaders.get(struct.unpack("<Q", p[:8])[0], (0, ""))[1] for p in need)
    print(f"{len(need)} pipelines played, {sum(p in have for p in need)} in the list, {bones} rewritten by the game")


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "alpha":
        alpha(sys.argv[2:-1], sys.argv[-1])
    elif len(sys.argv) >= 4 and sys.argv[1] == "merge":
        merge(sys.argv[2:-1], sys.argv[-1])
    elif len(sys.argv) == 4 and sys.argv[1] == "cover":
        cover(*sys.argv[2:])
    else:
        sys.exit(__doc__)
