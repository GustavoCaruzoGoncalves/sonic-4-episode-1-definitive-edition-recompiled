#!/usr/bin/env python3
"""Build the controller icons every platform uses from the CC0 sources.

    python3 scripts/gen_controller_glyphs.py [--sheet FILE.png]

Reads   assets/controller-glyphs/source/   (origins: docs/CONTROLLER_VISUAL_SYSTEM/ASSET_SOURCES_AND_LICENSES.md)
        android/app/src/main/res/raw/      (the project's own touch icons)
Writes  runtime/common/glyphs/glyph_pack.inc        what the runtimes and the launcher compile in
        android/app/src/main/res/raw/pad_*.png      the touch designs of Android

The order of GLYPHS and SETS is the one of runtime/common/glyphs/glyphs.h. Needs Pillow.
"""
import argparse
import math
import pathlib
import struct

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "assets/controller-glyphs/source"
RAW = ROOT / "android/app/src/main/res/raw"
CELL = 96

GLYPHS = ["south", "east", "west", "north", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select",
          "dpad", "up", "down", "left", "right", "leftright", "stick", "stickdown", "rstick", "rstickdown", "sl", "sr"]
SETS = ["touch", "switch", "joycon", "xbox360", "xboxone", "xboxseries", "xbox", "ps3", "ps4", "ps5", "playstation",
        "generic", "letters", "keyboard"]
BODIES = ["ps", "xbox", "pro", "joycon", "phone", "keyboard"]
LABEL_AT = {"ps3": .62, "ps4": .725}    # where the word starts
BODY_W, BODY_H = 328, 220          # the controller's part of D_OPT_CONT01, in its pixels


def load(path):
    return Image.open(path).convert("RGBA")


def trim(im):
    box = im.getchannel("A").point(lambda a: 255 if a > 8 else 0).getbbox()
    return im.crop(box) if box else im


def fit(im, size, pad=0.0):
    """Centred in a size x size cell, filling it but for `pad` of it on each side."""
    im = trim(im)
    room = size * (1 - 2 * pad)
    k = min(room / im.width, room / im.height)
    im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
    out = Image.new("RGBA", (size, size))
    out.alpha_composite(im, ((size - im.width) // 2, (size - im.height) // 2))
    return out


def smooth(size, draw, k=4):
    """draw(ImageDraw, k) at k times the size."""
    w, h = size
    im = Image.new("RGBA", (w * k, h * k))
    draw(ImageDraw.Draw(im), k)
    return im.resize((w, h), Image.LANCZOS)


def arrow_below(stick):
    """The stick with a yellow arrow under it: "pull down"."""
    out = Image.new("RGBA", (CELL, CELL))
    small = fit(stick, round(CELL * 0.80))
    out.alpha_composite(small, ((CELL - small.width) // 2, 0))
    c = CELL
    tip = smooth((c, c), lambda d, k: (
        d.polygon([(p[0] * k * c, p[1] * k * c) for p in [(.24, .72), (.76, .72), (.5, 1.0)]], fill=(40, 30, 0, 255)),
        d.polygon([(p[0] * k * c, p[1] * k * c) for p in [(.31, .755), (.69, .755), (.5, .955)]], fill=(255, 215, 40, 255))))
    out.alpha_composite(tip)
    return out


def both_sides(base, left, right):
    """One cross with its left and right arms lit: the left half of one, the right half of the other."""
    out = right.copy()
    out.paste(left.crop((0, 0, left.width // 2, left.height)), (0, 0))
    return out


def light_label(im, at):
    """The word under a START or OPTIONS button, white with a dark rim instead of dark: the game
    puts these on dark backgrounds too."""
    a = im.getchannel("A").copy()
    a.paste(0, (0, 0, im.width, round(im.height * at)))
    out = im.copy()
    out.paste((0, 0, 0, 0), (0, round(im.height * at), im.width, im.height))
    rim = Image.new("RGBA", im.size, (20, 22, 28, 255))
    rim.putalpha(a.filter(ImageFilter.MaxFilter(5)))
    word = Image.new("RGBA", im.size, (240, 243, 250, 255))
    word.putalpha(a)
    out.alpha_composite(rim)
    out.alpha_composite(word)
    return out


def cluster(up, down, left, right, lit=()):
    """Four separate buttons as one direction pad."""
    out = Image.new("RGBA", (192, 192))
    for name, im, at in (("up", up, (64, 0)), ("down", down, (64, 128)), ("left", left, (0, 64)), ("right", right, (128, 64))):
        im = fit(im, 64)
        if lit and name not in lit:
            im.putalpha(im.getchannel("A").point(lambda a: a * 45 // 100))
        out.alpha_composite(im, at)
    return out


def pill(text, w=150, h=96, rim=(147, 197, 253)):
    font = ImageFont.truetype(str(ROOT / "launcher/assets/fonts/InterDisplay-ExtraBold.ttf"), 58 if len(text) < 3 else 46)
    im = smooth((w, h), lambda d, k: d.rounded_rectangle((3 * k, 3 * k, (w - 3) * k, (h - 3) * k), 26 * k,
                                                      fill=(22, 33, 58, 240), outline=rim + (255,), width=6 * k))
    ImageDraw.Draw(im).text((w / 2, h / 2), text, font=font, fill=(255, 255, 255, 255), anchor="mm")
    return im


def badge(icon=None, pad=0.13):
    """The dark round button the touch icons sit on."""
    s = 192
    im = smooth((s, s), lambda d, k: d.ellipse((5 * k, 5 * k, (s - 5) * k, (s - 5) * k), fill=(22, 33, 58, 240),
                                             outline=(238, 244, 255, 255), width=9 * k))
    if icon:
        im.alpha_composite(fit(icon, s, pad))
    return im


def touch_stick(cap):
    """The cap inside its ring, with arrows: the action button has a star too."""
    s = 192
    im = smooth((s, s), lambda d, k: (
        d.ellipse((4 * k, 4 * k, (s - 4) * k, (s - 4) * k), fill=(22, 33, 58, 150), outline=(238, 244, 255, 255), width=6 * k),
        [d.polygon([((96 + a * x + b * y) * k, (96 + b * x - a * y) * k) for x, y in ((82, 0), (67, -13), (67, 13))], fill=(238, 244, 255, 255))
         for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))]))
    im.alpha_composite(fit(cap, 116), (38, 38))
    return im


def back_arrow():
    """TouchButton.drawBackArrow."""
    im, r, c = badge(), 96, 96
    pts = [(.38, -.09), (-.08, -.09), (-.08, -.30), (-.42, 0), (-.08, .30), (-.08, .09), (.38, .09)]
    im.alpha_composite(smooth(im.size, lambda d, k: d.polygon([((c + x * r) * k, (c + y * r) * k) for x, y in pts], fill=(255, 255, 255, 255))))
    return im


def positional(which, size=192):
    """Four buttons, the one meant is filled. No letter to be wrong about."""
    at = {"north": (.5, .19), "south": (.5, .81), "west": (.19, .5), "east": (.81, .5)}

    def draw(d, k):
        s = size * k
        for name, (x, y) in at.items():
            r = .165 * s
            on = name == which
            d.ellipse((x * s - r, y * s - r, x * s + r, y * s + r), fill=(245, 248, 255, 255) if on else (34, 38, 48, 235),
                      outline=(20, 22, 28, 255), width=round(.022 * s))
            r *= .87
            d.ellipse((x * s - r, y * s - r, x * s + r, y * s + r), outline=(245, 248, 255, 255), width=round(.02 * s))
    return smooth((size, size), draw)


def xelu(folder, names):
    return {g: load(SRC / "xelu" / folder / f"{n}.png") for g, n in names.items()}


def family(folder, prefix, faces, shoulders, start, select, dpad="Dpad"):
    s, e, w, n = faces
    l1, r1, l2, r2 = shoulders
    names = dict(south=s, east=e, west=w, north=n, l1=l1, r1=r1, l2=l2, r2=r2, l3="Left_Stick_Click", r3="Right_Stick_Click",
                 start=start, select=select, dpad=dpad, up="Dpad_Up", down="Dpad_Down", left="Dpad_Left", right="Dpad_Right",
                 stick="Left_Stick", rstick="Right_Stick")
    return xelu(folder, {g: prefix + v for g, v in names.items()})


def sets():
    xb, ps = ("A", "B", "X", "Y"), ("Cross", "Circle", "Square", "Triangle")
    bumpers, ones = ("LB", "RB", "LT", "RT"), ("L1", "R1", "L2", "R2")
    out = {
        "xbox360": family("xbox360", "360_", xb, bumpers, "Start_Alt", "Back_Alt"),
        "xboxone": family("xboxone", "XboxOne_", xb, bumpers, "Menu", "Windows"),
        "xboxseries": family("xboxseries", "XboxSeriesX_", xb, bumpers, "Menu", "View"),
        "ps3": family("ps3", "PS3_", ps, ones, "Start", "Select"),
        "ps4": family("ps4", "PS4_", ps, ones, "Options", "Share"),
        "ps5": family("ps5", "PS5_", ps, ones, "Options", "Share"),
        # Nintendo prints A on the right and B below.
        "switch": family("switch", "Switch_", ("B", "A", "Y", "X"), bumpers, "Plus", "Minus"),
    }
    for k in ("start", "select"):
        for p in ("ps3", "ps4"):
            out[p][k] = light_label(out[p][k], LABEL_AT[p])
    # The 100 px L and R of the pack have their letter outside the button, in black.
    out["switch"].update(l1=load(SRC / "xelu-256/Switch/Switch0062.png"), r1=load(SRC / "xelu-256/Switch/Switch0063.png"))
    rail = {k: load(SRC / f"kenney/switch_button_{k}.png") for k in ("sl", "sr")}
    dark = {k: Image.composite(Image.new("RGBA", v.size, (74, 76, 82, 255)), Image.new("RGBA", v.size), v.getchannel("A")) for k, v in rail.items()}
    for k, v in dark.items():                   # the letters are holes: fill them, as on the other icons
        a = v.getchannel("A")
        solid = a.copy()
        ImageDraw.floodfill(solid, (0, 0), 128)
        inside = solid.point(lambda p: 255 if p != 128 else 0)
        base = Image.composite(Image.new("RGBA", v.size, (196, 199, 206, 255)), Image.new("RGBA", v.size), inside)
        base.alpha_composite(v)
        out["switch"][k] = base
    j = dict(out["switch"])
    arrows = {d: load(SRC / f"xelu/switch/Switch_{d.title()}.png") for d in ("up", "down", "left", "right")}
    j.update(arrows)
    j["dpad"] = cluster(**arrows)
    j["leftright"] = cluster(**arrows, lit=("left", "right"))
    out["joycon"] = j

    # A model we do not know: what all of that brand share.
    out["xbox"] = dict(out["xboxone"], dpad=out["xboxseries"]["dpad"], **{k: out["xboxseries"][k] for k in ("up", "down", "left", "right")})
    out["playstation"] = dict(out["ps4"], start=out["ps3"]["start"], select=out["ps3"]["select"])
    plain = dict(out["xboxone"], **{k: out["ps4"][k] for k in ("l1", "r1", "l2", "r2")})
    out["generic"] = dict(plain, **{k: positional(k) for k in ("south", "east", "west", "north")})
    sw = {k: load(SRC / f"xelu/switch/Switch_{k}.png") for k in "ABXY"}
    out["letters"] = dict(out["xboxone"], south=sw["A"], east=sw["B"], west=sw["X"], north=sw["Y"])

    key = lambda n: load(SRC / f"xelu/keyboard/{n}_Key_Dark.png")
    a = {d: key(f"Arrow_{d.title()}") for d in ("up", "down", "left", "right")}
    out["keyboard"] = dict(south=key("Z"), east=key("X"), west=key("A"), north=key("S"), l1=key("Q"), r1=key("W"), l2=key("1"),
                           r2=key("2"), start=key("Enter"), select=key("Tab"), dpad=cluster(**a), leftright=cluster(**a, lit=("left", "right")),
                           stick=cluster(**a), stickdown=a["down"], rstick=cluster(**a), rstickdown=a["down"], **a)     # no key is L3 or R3

    icon = lambda n: load(RAW / f"icon_{n}.png")
    pad = icon("dpd")
    stick = touch_stick(badge(icon("analog"), 0.10))
    tri = lambda pts: smooth(pad.size, lambda d, k: d.polygon([(x * pad.width * k, y * pad.height * k) for x, y in pts], fill=(255, 224, 48, 255)))
    lit = {"up": [(.37, .26), (.63, .26), (.5, .05)], "down": [(.37, .74), (.63, .74), (.5, .95)],
           "left": [(.26, .36), (.26, .64), (.05, .5)], "right": [(.74, .36), (.74, .64), (.95, .5)]}
    t = dict(south=badge(icon("jump"), .12), east=back_arrow(), west=badge(icon("action"), .10), north=badge(icon("super"), .12),
             l1=pill("L1"), r1=pill("R1"), l2=pill("L2"), r2=pill("R2"), l3=pill("L3"), r3=pill("R3"), start=badge(icon("pause"), .10),
             select=pill("SEL"), dpad=pad, stick=stick, rstick=stick)
    for d, pts in lit.items():
        t[d] = Image.alpha_composite(pad, tri(pts))
    t["leftright"] = Image.alpha_composite(t["left"], tri(lit["right"]))
    out["touch"] = t

    for s in out.values():
        s.setdefault("leftright", both_sides(s["dpad"], s["left"], s["right"]))
        s.setdefault("stickdown", arrow_below(s["stick"]))
        s.setdefault("rstickdown", arrow_below(s["rstick"]))
    return out


# ---- controller bodies for the two diagrams ------------------------------------------------
def spline(points, n=14):
    out, c = [], len(points)
    for i in range(c):
        p = [points[(i + j - 1) % c] for j in range(4)]
        for s in range(n):
            t = s / n
            out.append(tuple(.5 * (2 * p[1][a] + (p[2][a] - p[0][a]) * t + (2 * p[0][a] - 5 * p[1][a] + 4 * p[2][a] - p[3][a]) * t * t
                                   + (3 * p[1][a] - p[0][a] - 3 * p[2][a] + p[3][a]) * t ** 3) for a in (0, 1)))
    return out


def mirrored(half):
    return half + [(BODY_W - x, y) for x, y in reversed(half)]


def body(kind):
    """Drawn here, not traced: only the outline tells the families apart, at the places the
    original picture has its buttons, so its yellow marks still point at the right ones."""
    fill, edge, inner = (18, 20, 30, 255), (92, 100, 122, 255), (30, 33, 46, 255)
    top = {"ps": [(164, 38), (120, 38), (92, 34), (60, 36), (34, 58), (18, 108), (8, 162), (8, 200), (26, 216), (48, 208), (70, 188), (96, 192), (130, 190), (164, 186)],
           "xbox": [(164, 40), (128, 40), (104, 30), (70, 32), (42, 48), (22, 92), (8, 150), (6, 196), (24, 216), (46, 208), (72, 182), (104, 198), (134, 194), (164, 190)],
           "pro": [(164, 36), (120, 36), (76, 32), (44, 42), (24, 78), (14, 128), (10, 176), (20, 210), (42, 212), (62, 192), (92, 196), (130, 196), (164, 194)]}

    def draw(d, k):
        up = lambda pts: [(x * k, y * k) for x, y in pts]
        box = lambda x0, y0, x1, y1: (x0 * k, y0 * k, x1 * k, y1 * k)
        w = round(2.5 * k)
        if kind in top:
            for x in (0, 1):                    # shoulders behind the body
                a, b = (52, 108) if not x else (BODY_W - 108, BODY_W - 52)
                d.rounded_rectangle(box(a, 6, b, 60), 14 * k, fill=inner, outline=edge, width=w)
            outline = spline(mirrored(top[kind]))
            d.polygon(up(outline), fill=fill)
            d.line(up(outline + outline[:2]), fill=edge, width=w, joint="curve")
        elif kind == "joycon":                  # on its side, the rail with SL and SR up
            d.rounded_rectangle(box(20, 30, 308, 60), 8 * k, fill=inner, outline=edge, width=w)
            d.rounded_rectangle(box(8, 40, 320, 176), 60 * k, fill=fill, outline=edge, width=w)
        elif kind == "phone":
            d.rounded_rectangle(box(2, 20, 326, 212), 26 * k, fill=fill, outline=edge, width=w)
            d.rounded_rectangle(box(16, 32, 312, 200), 12 * k, fill=(26, 46, 84, 255))
        else:
            d.rounded_rectangle(box(2, 30, 326, 206), 14 * k, fill=fill, outline=edge, width=w)
            for y in range(4):
                for x in range(12):
                    d.rounded_rectangle(box(12 + x * 25.5, 40 + y * 40, 34 + x * 25.5, 74 + y * 40), 5 * k, fill=inner)
    return smooth((BODY_W, BODY_H), draw)


# ---- packing -------------------------------------------------------------------------------
def qoi(im):
    """The pixel stream of the QOI format (qoiformat.org), without its header."""
    out, seen, prev, run = bytearray(), [(0, 0, 0, 0)] * 64, (0, 0, 0, 255), 0
    px = [(0, 0, 0, 0) if p[3] == 0 else p for p in im.getdata()]
    for i, p in enumerate(px):
        if p == prev:
            run += 1
            if run == 62 or i == len(px) - 1:
                out.append(0xC0 | run - 1)
                run = 0
            continue
        if run:
            out.append(0xC0 | run - 1)
            run = 0
        h = (p[0] * 3 + p[1] * 5 + p[2] * 7 + p[3] * 11) % 64
        if seen[h] == p:
            out.append(h)
        else:
            seen[h] = p
            wrap = lambda a: (a + 128) % 256 - 128
            if p[3] == prev[3]:
                r, g, b = (wrap(p[c] - prev[c]) for c in range(3))
                if all(-2 <= v <= 1 for v in (r, g, b)):
                    out.append(0x40 | r + 2 << 4 | g + 2 << 2 | b + 2)
                elif -32 <= g <= 31 and -8 <= r - g <= 7 and -8 <= b - g <= 7:
                    out += bytes((0x80 | g + 32, r - g + 8 << 4 | b - g + 8))
                else:
                    out += bytes((0xFE,) + p[:3])
            else:
                out += bytes((0xFF,) + p)
        prev = p
    return bytes(out)


def pack(images, bodies):
    blob, at, index = bytearray(), {}, []

    def put(im):
        data = qoi(im)
        if data not in at:
            at[data] = len(blob)
            blob.extend(data)
        return at[data]
    for s in SETS:
        index.append([put(images[s][g]) if g in images[s] else 0xFFFFFFFF for g in GLYPHS])
    shapes = [put(bodies[b]) for b in BODIES]
    lines = ["/* Made by scripts/gen_controller_glyphs.py; do not edit. */",
             f"#define GLYPH_PACK_SETS {len(SETS)}", f"#define GLYPH_PACK_GLYPHS {len(GLYPHS)}", f"#define GLYPH_PACK_BODIES {len(BODIES)}",
             "static const uint32_t glyph_at[GLYPH_PACK_SETS][GLYPH_PACK_GLYPHS] = {"]
    lines += ["    { " + ", ".join(f"0x{v:X}" for v in row) + f" }},    /* {s} */" for s, row in zip(SETS, index)]
    lines += ["};", "static const uint32_t body_at[GLYPH_PACK_BODIES] = { " + ", ".join(map(str, shapes)) + " };",
              f"static const uint8_t glyph_pack[{len(blob)}] = {{"]
    lines += [",".join(map(str, blob[i:i + 40])) + "," for i in range(0, len(blob), 40)]
    (ROOT / "runtime/common/glyphs/glyph_pack.inc").write_text("\n".join(lines + ["};", ""]))
    print(f"{len(at)} images, {len(blob) / 1024:.0f} KiB")


# ---- touch designs -------------------------------------------------------------------------


def touch_designs():
    """nintendo, xbox, playstation, generic; the classic ones are the project's own icons."""
    big = lambda folder, n: load(SRC / f"xelu-256/{folder}/{n}.png")
    sw = lambda n: big("Switch", f"Switch{n:04}")
    xb = lambda n: big("Xbox", f"Xbox{n:04}")
    ps = lambda n: big("Playstation", f"Playstation{n:04}")
    # A stick is two pictures: the ring stays, the cap follows the finger.
    cap = lambda im: im
    out = {
        "nintendo": dict(dpad=sw(55), stick=cap(sw(51)), jump=sw(44), action=sw(45), back=sw(43), pause=sw(67), super=sw(46)),
        "xbox": dict(dpad=xb(9), stick=cap(xb(5)), jump=xb(1), action=xb(4), back=xb(2), pause=xb(19), super=xb(3)),
        "playstation": dict(dpad=ps(29), stick=cap(ps(25)), jump=ps(24), action=ps(23), back=ps(21), pause=ps(39), super=ps(22)),
        "generic": dict(dpad=xb(9), stick=cap(xb(5)), jump=positional("south", 256), action=positional("west", 256),
                        back=positional("east", 256), pause=xb(19), super=positional("north", 256)),
    }
    return {d: {k: fit(v, 256, .02 if k != "pause" else .12) for k, v in s.items()} for d, s in out.items()}


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--sheet", help="also write a picture of everything")
    a = a.parse_args()
    images = {s: {g: fit(im, CELL, .02) for g, im in v.items()} for s, v in sets().items()}
    bodies = {b: body(b) for b in BODIES}
    pack(images, bodies)
    designs = touch_designs()
    for d, s in designs.items():
        for k, im in s.items():
            im.save(RAW / f"pad_{d}_{k}.png", optimize=True)
    if a.sheet:
        w = CELL + 8
        im = Image.new("RGB", (w * len(GLYPHS) + 90, (w + 4) * len(SETS) + 240 + 1060), (40, 80, 150))
        d = ImageDraw.Draw(im)
        for y, s in enumerate(SETS):
            d.text((4, y * (w + 4) + 40), s, fill="yellow")
            for x, g in enumerate(GLYPHS):
                if g in images[s]:
                    im.paste(images[s][g], (90 + x * w, y * (w + 4)), images[s][g])
        y = (w + 4) * len(SETS)
        for x, b in enumerate(BODIES):
            im.paste(bodies[b], (x * 340, y), bodies[b])
        for r, (n, s) in enumerate(designs.items()):
            for x, (k, v) in enumerate(s.items()):
                im.paste(v, (x * 262, y + 240 + r * 262), v)
        im.save(a.sheet)


if __name__ == "__main__":
    main()
