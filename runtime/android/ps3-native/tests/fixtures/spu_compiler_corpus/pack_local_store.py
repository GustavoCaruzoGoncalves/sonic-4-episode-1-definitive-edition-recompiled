#!/usr/bin/env python3
"""Pack every loadable SPU ELF segment into a zero-filled 256 KiB local store."""
import argparse
import struct
from pathlib import Path

LS_SIZE = 256 * 1024


def pack(elf: bytes) -> bytes:
    if len(elf) < 52 or elf[:4] != b"\x7fELF" or elf[4:6] != b"\x01\x02":
        raise ValueError("expected ELF32 big-endian input")
    if struct.unpack_from(">H", elf, 0x12)[0] != 23:
        raise ValueError("expected EM_SPU (machine 23)")
    phoff = struct.unpack_from(">I", elf, 0x1C)[0]
    phentsize, phnum = struct.unpack_from(">HH", elf, 0x2A)
    if phentsize != 32 or phoff + phentsize * phnum > len(elf):
        raise ValueError("invalid program-header bounds")
    image = bytearray(LS_SIZE)
    for index in range(phnum):
        off = phoff + index * phentsize
        p_type, p_off, p_vaddr, _paddr, p_filesz, p_memsz, _flags, _align = \
            struct.unpack_from(">IIIIIIII", elf, off)
        if p_type != 1:  # PT_LOAD
            continue
        if p_filesz > p_memsz or p_off + p_filesz > len(elf):
            raise ValueError(f"PT_LOAD {index} file bounds are invalid")
        if p_vaddr + p_memsz > LS_SIZE:
            raise ValueError(f"PT_LOAD {index} exceeds 256 KiB local store")
        image[p_vaddr:p_vaddr + p_filesz] = elf[p_off:p_off + p_filesz]
    return bytes(image)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("elf", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(pack(args.elf.read_bytes()))


if __name__ == "__main__":
    main()
