#!/usr/bin/env python3
"""Compare the executable of another region with the EU one and write where everything moved.

    make_region_map.py --eu EU.elf --region US --title-id NPUB30127 --elf US.elf --out runtime/regions/NPUB30127.json

The hooks, the patches and the list of functions of this project use the addresses of the EU
executable. The other regions hold the same code with a few functions changed, so nearly
everything is the same bytes at another address. The result has addresses only, nothing of the game.

How a pair of addresses is found, and never guessed:
 1. code: runs of instructions that are equal once the operands that hold an address are left out;
 2. functions inside a changed stretch: one body in each executable, equal in the same way;
 3. data: the table of addresses (TOC) read by the same instruction in both and what those entries
    point at; then equal content in sections of data. .bss has no content and its variables are not
    in the same order, so it is paired only between two proven addresses that moved alike.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

WINDOW = 24          # equal instructions in a row needed to trust a run again after a change
SEARCH = 4000        # instructions looked ahead for it


class Elf:
    def __init__(self, path: Path):
        self.raw = path.read_bytes()
        if self.raw[:6] != b"\x7fELF\x02\x02":
            raise SystemExit(f"{path}: not a big-endian ELF64")
        shoff, = struct.unpack_from(">Q", self.raw, 0x28)
        self.entry_opd, = struct.unpack_from(">Q", self.raw, 0x18)
        count, = struct.unpack_from(">H", self.raw, 0x3C)
        self.sections = []
        for i in range(count):
            _, kind, flags, addr, off, size, _, _, align, _ = struct.unpack_from(">IIQQQQIIQQ", self.raw, shoff + 64 * i)
            if flags & 2 and size and not flags & 0x400:                 # in memory, not thread-local
                self.sections.append((addr, size, off, kind == 8, bool(flags & 4), align))
        self.sha256 = hashlib.sha256(self.raw).hexdigest()

    def section(self, address: int):
        return next((s for s in self.sections if s[0] <= address < s[0] + s[1]), None)

    def word(self, address: int):
        s = self.section(address)
        if not s or s[3] or address + 4 > s[0] + s[1]:
            return None
        return struct.unpack_from(">I", self.raw, s[2] + address - s[0])[0]

    def code(self):
        return [(s[0], struct.unpack_from(f">{s[1] // 4}I", self.raw, s[2])) for s in self.sections if s[4]]


def shape(word: int) -> int:
    """The instruction without the operand that may hold an address."""
    op = word >> 26
    if op == 18:                                       # b, bl
        return word & 0xFC000003
    if op == 16:                                       # bc
        return word & 0xFFFF0003
    if op in (14, 15, 24, 25) or 32 <= op <= 62:       # addi, addis, ori, oris, loads and stores
        return word & 0xFFFF0000
    return word


def align_words(a, b):
    """Runs (index in a, index in b, length) of equal items."""
    runs, i, j, start = [], 0, 0, None
    while i < len(a) and j < len(b):
        if a[i] == b[j]:
            if start is None:
                start = (i, j)
            i += 1
            j += 1
            continue
        if start:
            runs.append((*start, i - start[0]))
            start = None
        found = None
        where: dict = {}
        limit = SEARCH
        for k in range(j, min(len(b) - WINDOW, j + limit) + 1):
            where.setdefault(b[k:k + WINDOW], k)
        best = None
        for k in range(i, min(len(a) - WINDOW, i + limit) + 1):
            if best is not None and k - i >= best:
                break
            hit = where.get(a[k:k + WINDOW])
            if hit is not None and (best is None or k - i + hit - j < best):
                best, found = k - i + hit - j, (k, hit)
        if not found:
            break
        i, j = found
    if start:
        runs.append((*start, i - start[0]))
    return runs


class Pairs:
    def __init__(self):
        self.to: dict[int, int] = {}
        self.bad: set[int] = set()

    def add(self, eu: int, other: int) -> bool:
        if self.to.setdefault(eu, other) != other:
            self.bad.add(eu)
            return False
        return True


def functions(elf: Elf, path: Path | None):
    if path:
        return sorted((int(f["start"], 16), int(f["end"], 16)) for f in json.loads(path.read_text()))
    return []


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--eu", type=Path, required=True)
    p.add_argument("--elf", type=Path, required=True)
    p.add_argument("--eu-functions", type=Path, help="input.functions.json of ppu_loader.py")
    p.add_argument("--functions", type=Path)
    p.add_argument("--region", required=True)
    p.add_argument("--title-id", required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    eu, other = Elf(a.eu), Elf(a.elf)
    code = Pairs()
    same_shape = []
    for (va, wa), (vb, wb) in zip(eu.code(), other.code()):
        for i, j, n in align_words(tuple(map(shape, wa)), tuple(map(shape, wb))):
            same_shape.append((va + 4 * i, vb + 4 * j, 4 * n))
            for k in range(n):
                code.to[va + 4 * (i + k)] = vb + 4 * (j + k)

    # Functions the runs missed: one candidate on each side, or none.
    def bodies(elf, funcs):
        out: dict = {}
        for start, end in funcs:
            words = [elf.word(x) for x in range(start, end, 4)]
            if len(words) >= 6 and None not in words:
                out.setdefault(tuple(map(shape, words)), []).append((start, end))
        return out
    fe, fo = functions(eu, a.eu_functions), functions(other, a.functions)
    be, bo = bodies(eu, fe), bodies(other, fo)
    moved = 0
    for body, where in be.items():
        there = bo.get(body, [])
        if len(where) == 1 and len(there) == 1 and where[0][0] not in code.to:
            moved += 1
            for k in range(0, where[0][1] - where[0][0], 4):
                code.to[where[0][0] + k] = there[0][0] + k

    # Data, from the instructions that read the TOC.
    toc_eu, toc_other = eu.word(eu.entry_opd + 4), other.word(other.entry_opd + 4)
    data = Pairs()
    for x, y in code.to.items():
        wx, wy = eu.word(x), other.word(y)
        if wx is None or wx >> 26 != 32 or (wx >> 16) & 31 != 2:         # lwz r, d(r2)
            continue
        dx, dy = ((w & 0xFFFF) - ((w & 0x8000) << 1) for w in (wx, wy))
        slot, slot_other = toc_eu + dx, toc_other + dy
        data.add(slot, slot_other)
        to, to_other = eu.word(slot), other.word(slot_other)
        sx, sy = eu.section(to or 0), other.section(to_other or 0)
        if sx and sy and not sx[4] and not sy[4]:
            data.add(to, to_other)
    proven = dict(data.to)

    # Whole data sections of the same order: equal content once pointers are left out.
    def leave_out(elf, words):
        return tuple(0xFFFFFFF1 if not w & 3 and elf.section(w) else w for w in words)
    for sx, sy in zip(eu.sections, other.sections):
        if sx[4] or sx[3] or sx[3] != sy[3]:
            continue
        wx = struct.unpack_from(f">{sx[1] // 4}I", eu.raw, sx[2])
        wy = struct.unpack_from(f">{sy[1] // 4}I", other.raw, sy[2])
        for i, j, n in align_words(leave_out(eu, wx), leave_out(other, wy)):
            for k in range(n):
                data.to.setdefault(sx[0] + 4 * (i + k), sy[0] + 4 * (j + k))
    # .bss: the order of the variables differs between regions, so only what lies between two
    # proven addresses that moved by the same amount is paired.
    for sx in (s for s in eu.sections if s[3]):
        known = [x for x in sorted(proven) if sx[0] <= x < sx[0] + sx[1] and x not in data.bad]
        for x, after in zip(known, known[1:]):
            if proven[x] - x == proven[after] - after:
                for between in range((x + 3) & ~3, after, 4):
                    data.to.setdefault(between, between + proven[x] - x)

    merged = {**data.to, **code.to}
    for x in data.bad:
        merged.pop(x, None)
    ranges = []
    for x in sorted(merged):
        y = merged[x]
        if ranges and ranges[-1][1] == x and ranges[-1][2] == y - x:
            ranges[-1][1] = x + 4
        else:
            ranges.append([x, x + 4, y - x])
    # Pairs settled by reading the code, with the reason; kept when the map is made again.
    by_hand = json.loads(a.out.read_text()).get("by_hand", {}) if a.out.exists() else {}
    result = {
        "region": a.region, "title_id": a.title_id,
        "eu_elf_sha256": eu.sha256, "elf_sha256": other.sha256,
        # What r2 holds. It points past the table, at whatever data is there, so no range has it right.
        "toc": [f"{toc_eu:08X}", f"{toc_other:08X}"],
        **({"by_hand": by_hand} if by_hand else {}),
        "ranges": [[f"{s:08X}", f"{e:08X}", d] for s, e, d in ranges],
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    head = {k: v for k, v in result.items() if k != "ranges"}
    text = json.dumps(head, indent=2)[:-2] + ',\n  "ranges": [\n' + ",\n".join(
        "    " + json.dumps(r) for r in result["ranges"]) + "\n  ]\n}\n"
    a.out.write_text(text, encoding="utf-8", newline="\n")
    total = sum(s[1] for s in eu.sections if s[4])
    paired = 4 * sum(1 for x in code.to if x in merged)
    print(f"{a.region}: code {paired}/{total} bytes, {moved} functions found by body, "
          f"{len(data.to)} data words, {len(data.bad)} disagreements, {len(ranges)} ranges")
    return 0


if __name__ == "__main__":
    sys.exit(main())
