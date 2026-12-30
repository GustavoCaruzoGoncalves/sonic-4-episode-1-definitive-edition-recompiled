#!/usr/bin/env python3
"""Every size of the official logo, from launcher/assets/branding/sonic4-logo.png and
sonic4-logo-emblem.png, the same picture on a transparent background. Needs Pillow.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
BRAND = ROOT / "launcher/assets/branding"
PACK = ROOT / "packaging/linux"
RES = ROOT / "android/app/src/main/res"


def emblem():
    out = Image.open(BRAND / "sonic4-logo-emblem.png").convert("RGBA")
    out = out.crop(out.getchannel("A").getbbox())
    side = max(out.size)
    square = Image.new("RGBA", (side, side))
    square.paste(out, ((side - out.width) // 2, (side - out.height) // 2))
    return square


def rounded(logo, size):
    big = Image.new("L", (size * 4, size * 4))
    ImageDraw.Draw(big).rounded_rectangle([0, 0, size * 4 - 1, size * 4 - 1], radius=size * 4 * 0.2, fill=255)
    out = logo.resize((size, size), Image.LANCZOS).convert("RGBA")
    out.putalpha(big.resize((size, size), Image.LANCZOS))
    return out


def save(image, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path, optimize=True)
    print(path.relative_to(ROOT), image.size)


def main():
    logo = Image.open(BRAND / "sonic4-logo.png").convert("RGB")
    ring = emblem()
    save(ring.resize((560, 560), Image.LANCZOS), BRAND / "emblem.png")
    save(ring.resize((128, 128), Image.LANCZOS), BRAND / "emblem-small.png")
    save(rounded(logo, 256), BRAND / "app-icon.png")
    logo.resize((256, 256), Image.LANCZOS).save(BRAND / "app-icon-switch.jpg", quality=95, subsampling=0)
    icons = [rounded(logo, s) for s in (256, 128, 64, 48, 32, 16)]
    icons[0].save(BRAND / "app-icon.ico", append_images=icons[1:], sizes=[i.size for i in icons])
    for size in (16, 32, 48, 64, 128, 256):
        save(rounded(logo, size), PACK / f"sonic4-recompiled-{size}.png")
    save(rounded(logo, 256), PACK / "sonic4-recompiled.png")
    # Adaptive icon: 108dp canvas of which the launcher shows the middle 72dp.
    for name, scale in (("mdpi", 1), ("hdpi", 1.5), ("xhdpi", 2), ("xxhdpi", 3), ("xxxhdpi", 4)):
        canvas = round(108 * scale)
        front = Image.new("RGBA", (canvas, canvas))
        inner = round(70 * scale)
        front.paste(ring.resize((inner, inner), Image.LANCZOS), ((canvas - inner) // 2,) * 2)
        save(front, RES / f"mipmap-{name}/ic_launcher_foreground.png")
        save(rounded(logo, round(48 * scale)), RES / f"mipmap-{name}/ic_launcher.png")


if __name__ == "__main__":
    sys.exit(main())
