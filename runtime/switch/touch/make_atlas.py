#!/usr/bin/env python3
"""Pack the Android touch images into one 768x768 picture (grey, alpha): make_atlas.py RES_RAW OUT
Cells of 256, in the order of the enum in nx_touch.h. The back arrow, the stick's track and
the ring are drawn by code on Android (TouchButton, TouchAnalog), so they are drawn here.
After it, 256x384 with the HUD button in cells of 128: classic, dark and light, each also while editing."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw
raw, out = Path(sys.argv[1]), Path(sys.argv[2])
N, S = 256, 1024
def icon(name):
    im = Image.open(raw / f"icon_{name}.png").convert("LA"); k = (N - 4) / max(im.size)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    cell = Image.new("LA", (N, N), (255, 0)); cell.paste(im, ((N - im.width) // 2, (N - im.height) // 2)); return cell
def drawn(shapes):
    im = Image.new("LA", (S, S), (255, 0)); d = ImageDraw.Draw(im); r = S / 2 - 8; c = S / 2
    for kind, *a in shapes:
        if kind == "disc": q = a[0] * r; d.ellipse((c - q, c - q, c + q, c + q), fill=a[1])
        elif kind == "ring": q = a[0] * r; d.ellipse((c - q, c - q, c + q, c + q), outline=a[2], width=round(a[1] * r))
        else: d.polygon([(c + x * r, c + y * r) for x, y in a[0]], fill=a[1])
    return im.resize((N, N), Image.LANCZOS)
arrow = [(.38, -.09), (-.08, -.09), (-.08, -.30), (-.42, 0), (-.08, .30), (-.08, .09), (.38, .09)]
back = drawn([("disc", 1, (18, 190)), ("ring", .985, .05, (243, 255)), ("poly", arrow, (255, 255))])
track = drawn([("disc", .96, (18, 105)), ("ring", .98, .045, (243, 190))])
ring = drawn([("ring", 1, .06, (255, 255))])
sheet = Image.new("LA", (3 * N, 3 * N), (255, 0))
for i, im in enumerate([icon("dpd"), icon("analog"), icon("jump"), icon("action"), back, icon("pause"), icon("super"), track, ring]):
    sheet.paste(im, (i % 3 * N, i // 3 * N))
hud = Image.new("LA", (2 * 128, 3 * 128), (255, 0))
for y, look in enumerate(("classic", "dark", "light")):
    for x, state in enumerate(("", "_done")):
        hud.paste(Image.open(raw / f"hud_{look}{state}.png").convert("LA").resize((124, 124), Image.LANCZOS), (x * 128 + 2, y * 128 + 2))
# Grey times alpha, so that the smoothing at an edge does not pull in the colour of empty pixels.
raw_bytes = sheet.tobytes() + hud.tobytes()
out.write_bytes(bytes(v for i in range(0, len(raw_bytes), 2) for v in ((raw_bytes[i] * raw_bytes[i + 1] + 127) // 255, raw_bytes[i + 1])))
if len(sys.argv) > 3: sheet.save(sys.argv[3])
