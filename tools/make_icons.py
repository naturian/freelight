#!/usr/bin/env python3
"""Generates res/freelight.ico (app) and res/tray.ico (notification area).

Run from the repository root:  python3 tools/make_icons.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(ROOT, "res")

LIGHT = (255, 190, 60)
CORE = (255, 246, 214)


def app_icon(size: int) -> Image.Image:
    s = size * 4  # supersample
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    # rounded-square background with a vertical gradient
    bg = Image.new("RGBA", (s, s))
    top, bottom = (40, 44, 56), (16, 18, 24)
    px = bg.load()
    for y in range(s):
        t = y / (s - 1)
        c = tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3))
        for x in range(s):
            px[x, y] = c + (255,)
    mask = Image.new("L", (s, s), 0)
    r = int(s * 0.22)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, s - 1, s - 1], radius=r, fill=255)
    img.paste(bg, (0, 0), mask)

    # a beam from the top left onto a pool of light
    lamp, cx, cy, rx, ry = (s * 0.25, s * 0.17), s * 0.56, s * 0.70, s * 0.29, s * 0.135
    beam = Image.new("RGBA", (s, s), LIGHT + (0,))
    bd = ImageDraw.Draw(beam)
    bd.polygon([lamp, (cx + rx * 0.97, cy - ry * 0.35), (cx - rx * 0.97, cy + ry * 0.35)],
               fill=LIGHT + (120,))
    beam = beam.filter(ImageFilter.GaussianBlur(s * 0.008))
    img = Image.alpha_composite(img, beam)
    glow = Image.new("RGBA", (s, s), LIGHT + (0,))
    ImageDraw.Draw(glow).ellipse([cx - rx * 1.2, cy - ry * 1.4, cx + rx * 1.2, cy + ry * 1.4],
                                 fill=LIGHT + (120,))
    glow = glow.filter(ImageFilter.GaussianBlur(s * 0.05))
    img = Image.alpha_composite(img, Image.composite(glow, Image.new("RGBA", (s, s)), mask))
    d = ImageDraw.Draw(img)
    d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=LIGHT + (255,))
    d.ellipse([cx - rx * 0.62, cy - ry * 0.6, cx + rx * 0.62, cy + ry * 0.6], fill=CORE + (255,))
    r = s * 0.075
    d.ellipse([lamp[0] - r, lamp[1] - r, lamp[0] + r, lamp[1] + r], fill=CORE + (255,))
    return img.resize((size, size), Image.LANCZOS)


def tray_icon(size: int) -> Image.Image:
    s = size * 8
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c = s / 2
    outer = s * 0.46
    ring = max(s * 0.07, 8)
    # dark outline keeps it visible on light taskbars
    d.ellipse([c - outer, c - outer, c + outer, c + outer], fill=(20, 22, 28, 235))
    inner = outer - ring
    d.ellipse([c - inner, c - inner, c + inner, c + inner], fill=LIGHT + (255,))
    core = inner * 0.42
    d.ellipse([c - core - inner * 0.2, c - core - inner * 0.22, c + core - inner * 0.2,
               c + core - inner * 0.22], fill=CORE + (255,))
    return img.resize((size, size), Image.LANCZOS)


def save_ico(path, frames):
    frames = sorted(frames, key=lambda im: im.size[0], reverse=True)
    frames[0].save(path, format="ICO", sizes=[im.size for im in frames],
                   append_images=frames[1:])


def main():
    os.makedirs(RES, exist_ok=True)
    save_ico(os.path.join(RES, "freelight.ico"),
             [app_icon(n) for n in (256, 128, 64, 48, 40, 32, 24, 20, 16)])
    save_ico(os.path.join(RES, "tray.ico"), [tray_icon(n) for n in (64, 48, 40, 32, 24, 20, 16)])
    app_icon(512).save(os.path.join(RES, "freelight-512.png"))
    print("icons written to", RES)


if __name__ == "__main__":
    main()
