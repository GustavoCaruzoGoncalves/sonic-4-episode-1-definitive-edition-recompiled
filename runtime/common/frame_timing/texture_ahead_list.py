#!/usr/bin/env python3
"""Make texture_ahead_list.inc from the files the game writes beside its pipeline cache (<cache>.textures).

Play, or let a script play, all of the game with an empty list and give the files of all runs; names already in
the list stay. The order is the one in which the textures were drawn.

  texture_ahead_list.py FILE.textures [FILE.textures ...]
"""
from pathlib import Path
import re
import struct
import sys

LIST = Path(__file__).with_name("texture_ahead_list.inc")
HEAD = "/* Names of the textures that the game draws (texture_ahead.h). Made with texture_ahead_list.py. */\n"


def main(files: list[str]) -> None:
    names = dict.fromkeys(int(n, 16) for n in re.findall(r"0x([0-9a-f]{16})", LIST.read_text() if LIST.exists() else ""))
    before = len(names)
    for f in files:
        data = Path(f).read_bytes()
        names.update(dict.fromkeys(n for n, in struct.iter_unpack("<Q", data[:len(data) // 8 * 8]) if n))
    rows = [f"0x{n:016x}u," for n in names]
    LIST.write_text(HEAD + "".join("    " + " ".join(rows[i:i + 6]) + "\n" for i in range(0, len(rows), 6)))
    print(f"{len(names)} names, {len(names) - before} new")


if __name__ == "__main__":
    main(sys.argv[1:]) if len(sys.argv) > 1 else sys.exit(__doc__)
