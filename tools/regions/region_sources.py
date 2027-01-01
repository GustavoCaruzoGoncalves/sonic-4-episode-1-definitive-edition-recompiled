#!/usr/bin/env python3
"""Addresses of the EU executable in this project's sources -> those of another region.

    region_sources.py --map runtime/regions/NPUB30127.json --tree runtime/common --out DIR   copies to compile
    region_sources.py --map runtime/regions/NPUB30127.json --selection boot_selection.json \\
                      --functions input.functions.json --imports input.imports.json --out selection.json

    region_sources.py --map runtime/regions/NPUB30127.json --switch runtime/switch --out DIR

The sources keep one address, the EU one. Only what is written as a game address is changed:
func_XXXXXXXX, loc_XXXXXXXX, SONIC4_UW_HOOK(XXXXXXXX), sonic4_uw_XXXXXXXX, 0x00XXXXXX inside the
executable, and the first column of mods/functions.txt. An address without a pair stops the build:
a wrong one would write over something else in silence.
"""
from __future__ import annotations

import argparse
import bisect
import json
from pathlib import Path
import re
import sys

SOURCES = {".c", ".cpp", ".h", ".inc"}
IMAGE = (0x00010200, 0x00467000)
NAMED = r"(?<![0-9A-Za-z_])(?:func_|loc_|sonic4_uw_|SONIC4_UW_HOOK\()([0-9A-F]{8})(?![0-9A-Za-z])"
LITERAL = r"\b0x(00[0-9A-Fa-f]{6})(?=[uU]?[lL]{0,2}\b)"
LISTED = r"^([0-9A-F]{8})(?=\s+\w)"
COMMENT = r"/\*.*?\*/|//[^\n]*"
TOKENS = re.compile(f"(?P<comment>{COMMENT})|{NAMED}|{LITERAL}", re.S)


class RegionMap:
    def __init__(self, path: Path):
        d = json.loads(path.read_text(encoding="utf-8"))
        self.title_id, self.region, self.elf_sha256 = d["title_id"], d["region"], d["elf_sha256"]
        self.ranges = [(int(s, 16), int(e, 16), delta) for s, e, delta in d["ranges"]]
        self.ranges += [(int(a, 16), int(a, 16) + 1, int(b, 16) - int(a, 16)) for a, (b, _) in d.get("by_hand", {}).items()]
        self.ranges.sort()
        self.toc = tuple(int(x, 16) for x in d["toc"])
        self.starts = [r[0] for r in self.ranges]

    def get(self, address: int) -> int | None:
        if address == self.toc[0]:
            return self.toc[1]
        i = bisect.bisect_right(self.starts, address) - 1
        if i >= 0 and address < self.ranges[i][1]:
            return address + self.ranges[i][2]
        return None


def translate(text: str, m: RegionMap, listed: bool = False) -> tuple[str, list[str]]:
    """The text for that region, and the addresses with no pair."""
    missing: list[str] = []

    def move(digits: str) -> str:
        address = int(digits, 16)
        if not IMAGE[0] <= address < IMAGE[1]:
            return digits
        to = m.get(address)
        if to is None:
            missing.append(digits.upper())
            return digits
        return f"{to:08X}"

    if listed:
        return re.sub(LISTED, lambda k: move(k[1]), text, flags=re.M), missing

    def change(k: re.Match) -> str:
        if k["comment"] is not None:
            return k[0]
        group = 2 if k[2] else 3
        start = k.start(group) - k.start()
        return k[0][:start] + move(k[group]) + k[0][start + 8:]
    return TOKENS.sub(change, text), missing


# The Switch's own tools name functions in tables: "00186F0C", fn_00186F0C, _Z11fn_0016DFA0P11..., 0x460418u.
# The SPU program is the same in every edition, so its functions keep their names.
BARE = r"(?<![0-9A-Fa-f])(?<!spu_func_)(00[0-9A-F]{6})(?![0-9A-Fa-f])|(?<![0-9A-Za-z_])0x([0-9A-Fa-f]{6})(?=u?\b)"


# The C sources of the Switch that name addresses of the game. The others are left as they are, because
# many of their numbers are colours; GAME_MEMORY finds one that should have been in this list.
SWITCH_C = {"include/nx_skip.h", "src/nx_skip.cpp", "bench/lab_goto.h", "bench/rsx_count_backend.c"}
GAME_MEMORY = re.compile(r"(?:vm_base \+ |vm_(?:read|write)\d+\(|guest_\w+\()(?:\(uint32_t\))?0x[0-9A-Fa-f]{6,8}|(?:sonic4_uw_|(?<!spu_)func_)00[0-9A-F]{6}")


def translate_bare(text: str, m: RegionMap) -> tuple[str, list[str]]:
    missing: list[str] = []

    def change(k: re.Match) -> str:
        digits = k[1] or k[2]
        address = int(digits, 16)
        if not IMAGE[0] <= address < IMAGE[1]:
            return k[0]
        to = m.get(address)
        if to is None:
            missing.append(digits)
            return k[0]
        return f"{to:08X}" if k[1] else f"0x{to:X}"
    return re.sub(BARE, change, text), missing


def switch_tools(m: RegionMap, source: Path, out: Path) -> None:
    """runtime/switch with the addresses of the region, to build from. An order of functions
    (hot_functions) may lack one; a rewrite of a function may not."""
    # sym.py reads dumps on the computer; nothing is built from it.
    names = [*source.glob("*.py"), *source.glob("*.ld"), *(f for f in (source / "ppu_hot").glob("*") if f.name != "sym.py")]
    for f in sorted(x for x in source.rglob("*") if x.is_file() and "__pycache__" not in x.parts):
        rel = f.relative_to(source)
        to = out / rel
        if f not in names and rel.as_posix() not in SWITCH_C:
            if f.suffix in SOURCES and "tests" not in rel.parts:
                code = re.sub(COMMENT, "", f.read_text(encoding="utf-8"), flags=re.S)
                if found := GAME_MEMORY.search(code):
                    raise SystemExit(f"{f}: {found[0]} is an address of the game; add the file to SWITCH_C")
            to.parent.mkdir(parents=True, exist_ok=True)
            data = f.read_bytes()
            if not to.exists() or to.read_bytes() != data:
                to.write_bytes(data)
            continue
        text, missing = translate_bare(f.read_text(encoding="utf-8"), m)
        # bench/ only measures: the end of a search in memory has no pair, and may stay.
        if missing and not f.name.startswith("hot_functions") and rel.parts[0] != "bench":
            raise SystemExit(f"{f}: no pair in {m.region} for {', '.join(sorted(set(missing)))}")
        write(to, text)
        if missing:
            print(f"{f.name}: {len(set(missing))} addresses have no pair")


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8", newline="\n")


def selection(m: RegionMap, eu: dict, functions: list[dict], imports: list[dict]) -> dict:
    """The recorded functions at their new places, and the functions and imports that only this region has.

    The EU selection also names import stubs and entries in the middle of a function, which the list
    of functions does not have. boot_subset.py stops the build if one of these has no body.
    """
    starts = {int(f["start"], 16) for f in functions} | {int(i["stub"], 16) for i in imports}
    moved = {to for a in eu["selected"] if (to := m.get(a)) is not None}
    paired = [(s + d, e + d) for s, e, d in m.ranges]
    paired.sort()
    keys = [p[0] for p in paired]

    def is_paired(a: int) -> bool:
        i = bisect.bisect_right(keys, a) - 1
        return i >= 0 and a < paired[i][1]
    entry = m.get(eu["entry"])
    if entry is None:
        raise SystemExit("the entry point has no pair")
    return {"entry": entry, "selected": sorted(moved | {a for a in starts if not is_paired(a)}), "unprepared_targets": []}


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--map", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--tree", type=Path, help="every source under this folder, with its folders")
    p.add_argument("--switch", type=Path, help="runtime/switch")
    p.add_argument("--profile", type=Path, help="a profile of LLVM as text")
    p.add_argument("--selection", type=Path)
    p.add_argument("--functions", type=Path)
    p.add_argument("--imports", type=Path)
    a = p.parse_args()
    m = RegionMap(a.map)
    if a.selection:
        result = selection(m, json.loads(a.selection.read_text()), json.loads(a.functions.read_text()),
                           json.loads(a.imports.read_text()))
        write(a.out, json.dumps(result) + "\n")
        print(f"{m.region}: {len(result['selected'])} functions")
        return 0
    if a.switch:
        switch_tools(m, a.switch, a.out)
        return 0
    if a.profile:
        write(a.out, translate_bare(a.profile.read_text(encoding="utf-8"), m)[0])
        return 0
    if not a.tree:
        p.error("--tree or --selection")
    failed = False
    kept = set()
    for f in sorted(x for x in a.tree.rglob("*") if x.is_file()):
        rel = f.relative_to(a.tree)
        if {"tests", "build", "__pycache__"} & set(rel.parts[:-1]) and "tests" not in rel.parts:
            continue
        out = a.out / rel
        kept.add(out)
        # A compiled shader is numbers too, and some of them look like addresses.
        if (f.suffix not in SOURCES or f.name.endswith("_spv.h")) and rel.as_posix() != "mods/functions.txt":
            data = f.read_bytes()
            if not out.exists() or out.read_bytes() != data:
                out.parent.mkdir(parents=True, exist_ok=True)
                out.write_bytes(data)
            continue
        text, missing = translate(f.read_text(encoding="utf-8"), m, f.suffix == ".txt")
        # A test may name an address that no longer exists; nothing of the game is built from it.
        if missing and "tests" not in rel.parts:
            failed = True
            print(f"{f}: no pair in {m.region} ({m.title_id}) for {', '.join(sorted(set(missing)))}", file=sys.stderr)
        write(out, text)
    # Mods write addresses of the EU program too, and are not compiled: script.cpp looks them up here.
    moves = a.out / "mods/region_moves.inc"
    kept.add(moves)
    write(moves, "".join(f"{{{s}u,{e}u,{d}}},\n" for s, e, d in m.ranges))
    for old in [x for x in a.out.rglob("*") if x.is_file() and x not in kept]:
        old.unlink()
    print(f"{m.region} ({m.title_id})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
