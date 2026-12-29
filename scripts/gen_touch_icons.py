#!/usr/bin/env python3
"""Draw the pause button of the classic touch design and the HUD button of every design.

    python3 scripts/gen_touch_icons.py [preview.png]

Writes android/app/src/main/res/raw/{icon_pause,hud_*}.png. Android shows them as they are and
runtime/switch/touch/make_atlas.py packs them for the Switch. Needs Pillow; the letters are l10n/fonts/heavy.ttf.
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
RAW = ROOT / "android/app/src/main/res/raw"
S, SLANT = 2048, 0.2            # drawn large and made smaller; the lean of the bars and letters
GOLD = (255, 214, 90)

# Rings from the outside in: (part of the radius, colour), and the colour of the symbol.
LOOKS = {
    "classic": ([(1, (0, 0, 0)), (.90, (255, 255, 255)), (.835, (0, 0, 0))], (255, 255, 255)),
    "dark": ([(1, (30, 30, 30)), (.88, (48, 48, 48)), (.77, (97, 97, 97)), (.69, (79, 79, 79))], (225, 225, 225)),
    "light": ([(1, (70, 70, 72)), (.90, (150, 152, 158)), (.77, (225, 228, 234)), (.69, (187, 190, 196))], (72, 74, 78)),
}


def disc(look, ring=None):
    im = Image.new("RGBA", (S, S), (*look[0][0][1], 0))
    d = ImageDraw.Draw(im)
    for i, (part, colour) in enumerate(look[0]):
        r = part * (S / 2 - 8)
        d.ellipse((S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r), fill=ring if ring and i == len(look[0]) - 2 else colour)
    return im


def stamp(im, mask, colour):
    im.paste(Image.new("RGBA", im.size, (*colour, 255)), (0, 0), mask)
    return im


def lean(mask):
    return mask.transform(mask.size, Image.AFFINE, (1, SLANT, -SLANT * S / 2, 0, 1, 0), Image.BICUBIC)


def bars():
    mask = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(mask)
    w, h, gap = .125 * S, .40 * S, .10 * S
    for x in (S / 2 - gap / 2 - w, S / 2 + gap / 2):
        d.rounded_rectangle((x, S / 2 - h / 2, x + w, S / 2 + h / 2), radius=.03 * S, fill=255)
    return lean(mask)


def letters(text, wide):
    size = 100
    path = str(ROOT / "l10n/fonts/heavy.ttf")
    size = round(size * wide * S / ImageFont.truetype(path, size).getlength(text))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).text((S / 2, S / 2), text, font=ImageFont.truetype(path, size), fill=255, anchor="mm")
    box = mask.getbbox()
    centred = Image.new("L", (S, S), 0)
    centred.paste(mask.crop(box), ((S - box[2] + box[0]) // 2, (S - box[3] + box[1]) // 2))
    return lean(centred)


def check():
    mask = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(mask)
    points, w = [(.31 * S, .52 * S), (.44 * S, .65 * S), (.69 * S, .37 * S)], .095 * S
    d.line(points, fill=255, width=round(w), joint="curve")
    for x, y in points:
        d.ellipse((x - w / 2, y - w / 2, x + w / 2, y + w / 2), fill=255)
    return mask


def main():
    made = {"icon_pause": stamp(disc(LOOKS["classic"]), bars(), LOOKS["classic"][1])}
    for name, look in LOOKS.items():
        wide = .56 if name == "classic" else .50
        made[f"hud_{name}"] = stamp(disc(look), letters("HUD", wide), look[1])
        made[f"hud_{name}_done"] = stamp(disc(look, GOLD), check(), GOLD if name != "light" else look[1])
    for name, im in made.items():
        made[name] = im.resize((256, 256), Image.LANCZOS)
        made[name].save(RAW / f"{name}.png", optimize=True)
    if len(sys.argv) > 1:
        sheet = Image.new("RGBA", (270 * len(made), 270), (74, 122, 74, 255))
        for i, im in enumerate(made.values()):
            sheet.alpha_composite(im, (270 * i + 7, 7))
        sheet.save(sys.argv[1])


if __name__ == "__main__":
    main()
