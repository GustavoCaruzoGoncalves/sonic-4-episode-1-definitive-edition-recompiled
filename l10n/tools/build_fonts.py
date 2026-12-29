#!/usr/bin/env python3
"""Builds the font subsets in l10n/fonts from upstream OFL fonts.

Run again after adding characters to a catalogue (the tests say when):
    python3 l10n/tools/build_fonts.py <folder with the upstream fonts>
The folder needs NotoSans[wdth,wght].ttf, Montserrat[wght].ttf,
RussoOne-Regular.ttf and NotoSansCJK-Regular.ttc / NotoSansCJK-Bold.ttc.
With --cjk after it only the East Asian fonts are built, from the two Noto CJK files.
Requires fonttools.
"""
import glob
import json
import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CJK = {"ja": 0, "ko": 1, "zh-CN": 2, "zh-TW": 3}


def strings(value):
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for v in value.values():
            yield from strings(v)
    elif isinstance(value, list):
        for v in value:
            yield from strings(v)


def used(lang):
    """Every character the catalogue and the trophy texts need in a language."""
    out = set()
    # The launcher's own texts too: it draws the ones of the options screen inside the game.
    files = [f"{ROOT}/catalog/{lang}.json", f"{ROOT}/../launcher/data/trophy_{lang}.json",
             f"{ROOT}/../launcher/locales/{lang}.json"]
    for path in filter(os.path.exists, files):
        for s in strings(json.load(open(path, encoding="utf-8"))):
            out |= set(s)
    return out


def write(font, chars, name):
    opt = subset.Options()
    opt.layout_features = []
    opt.hinting = False
    opt.desubroutinize = True
    opt.notdef_outline = True
    opt.name_IDs = [0, 1, 2, 4, 6, 13, 14]
    s = subset.Subsetter(opt)
    s.populate(unicodes=[ord(c) for c in chars])
    s.subset(font)
    # The OFL does not let a modified font keep a reserved name ("Russo").
    for rec in list(font["name"].names):
        if rec.nameID in (1, 2, 4, 6):
            label = {1: "S4 L10n " + name, 2: "Regular", 4: "S4 L10n " + name, 6: "S4L10n-" + name.split(".")[0]}
            font["name"].setName(label[rec.nameID], rec.nameID, rec.platformID, rec.platEncID, rec.langID)
    path = f"{ROOT}/fonts/{name}"
    font.save(path)
    print(f"{os.path.getsize(path):>8}  {len(font.getGlyphOrder()):>5} glyphs  {name}")


def latin_fonts(find):
    latin = {chr(c) for r in ((0x20, 0x7F), (0xA0, 0x180), (0x400, 0x460)) for c in range(*r)}
    latin |= set("ҐґȘșȚț–—‘’‚“”„•…‹›€™№")
    body = instancer.instantiateVariableFont(TTFont(find("NotoSans[wdth,wght].ttf")), {"wght": 500, "wdth": 100})
    write(body, latin, "body.ttf")
    ui = instancer.instantiateVariableFont(TTFont(find("Montserrat[wght].ttf")), {"wght": 700})
    write(ui, latin, "ui.ttf")
    write(TTFont(find("RussoOne-Regular.ttf")), latin, "heavy.ttf")


def main():
    src = sys.argv[1]
    find = lambda n: next(p for p in glob.glob(f"{glob.escape(src)}/**/*", recursive=True) if p.endswith(n))
    if "--cjk" not in sys.argv:
        latin_fonts(find)

    basic = {chr(c) for r in ((0x20, 0x7F), (0xA0, 0x100)) for c in range(*r)} | set("…–—‘’“”·")
    kana = {chr(c) for c in range(0x3000, 0x3100)} | {chr(c) for c in range(0xFF01, 0xFF60)}
    # Japanese trophy texts come from the player's own trophy pack, so their
    # characters are not known here: include every JIS X 0208 level 1 kanji.
    level1 = {bytes((r, c)).decode("euc_jp", "ignore") for r in range(0xB0, 0xD0) for c in range(0xA1, 0xFF)} - {""}
    for lang, face in CJK.items():
        need = used(lang) | basic | (kana if lang == "ja" else set("、。，！？：；（）「」『』《》"))
        for weight in ("Regular", "Bold"):
            chars = need | level1 if (lang, weight) == ("ja", "Regular") else need
            font = TTFont(find(f"NotoSansCJK-{weight}.ttc"), fontNumber=face)
            write(font, chars, f"cjk-{lang}-{weight.lower()}.otf")


main()
