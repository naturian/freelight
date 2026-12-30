#!/usr/bin/env python3
"""Generates res/freelight.ico (app), res/tray.ico (notification area) and res/icons/ (the menus of Linux)
and store/Assets/ (the package for the Microsoft Store).

Run from the repository root:  python3 tools/make_icons.py
"""
import os

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(ROOT, "res")

LIGHT = (255, 190, 60)
EDGE = (214, 140, 20)
INK = (30, 30, 36)


def disc_with_arrow(size: int, margin: float, rim: float) -> Image.Image:
    """A round yellow light with the "next" arrow. Drawn large and scaled down."""
    k = 8 if size <= 64 else 4
    s = size * k
    img = Image.new("RGBA", (s, s), LIGHT + (0,))
    d = ImageDraw.Draw(img)
    m = s * margin
    if rim:  # keeps the edge visible on a light taskbar
        d.ellipse([m, m, s - 1 - m, s - 1 - m], fill=EDGE + (255,))
        m += s * rim
    d.ellipse([m, m, s - 1 - m, s - 1 - m], fill=LIGHT + (255,))
    # Small sizes get a bolder arrow, or it would turn grey.
    w = s * (0.15 if size <= 24 else 0.125 if size <= 48 else 0.11)
    dx, dy, cx, cy = s * 0.115, s * 0.2, s * 0.53, s * 0.5
    pts = [(cx - dx, cy - dy), (cx + dx, cy), (cx - dx, cy + dy)]
    d.line(pts, fill=INK + (255,), width=round(w))
    for x, y in pts:  # round ends and corner
        d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=INK + (255,))
    return img.resize((size, size), Image.LANCZOS)


def app_icon(size: int) -> Image.Image:
    return disc_with_arrow(size, 0.04 if size > 48 else 0.0, 0)


def tray_icon(size: int) -> Image.Image:
    return disc_with_arrow(size, 0.0, 0.05)


def save_ico(path, frames):
    frames = sorted(frames, key=lambda im: im.size[0], reverse=True)
    frames[0].save(path, format="ICO", sizes=[im.size for im in frames],
                   append_images=frames[1:])


def store_tile(size: int, part: float) -> Image.Image:
    """The icon in the middle of a transparent tile, filling this part of it."""
    img = Image.new("RGBA", (size, size), LIGHT + (0,))
    inner = round(size * part)
    img.paste(app_icon(inner), ((size - inner) // 2,) * 2)
    return img


def store_icons(folder):
    os.makedirs(folder, exist_ok=True)

    def save(img, name):
        img.save(os.path.join(folder, name + ".png"), optimize=True)

    for scale in (100, 200, 400):
        save(store_tile(44 * scale // 100, 0.8), f"Square44x44Logo.scale-{scale}")
        save(store_tile(150 * scale // 100, 0.55), f"Square150x150Logo.scale-{scale}")
        save(store_tile(50 * scale // 100, 0.9), f"StoreLogo.scale-{scale}")
    for n in (16, 20, 24, 32, 48, 256):  # the taskbar and the Start menu, on dark and on light
        for form in ("", "_altform-unplated", "_altform-lightunplated"):
            save(app_icon(n), f"Square44x44Logo.targetsize-{n}{form}")


def main():
    os.makedirs(RES, exist_ok=True)
    save_ico(os.path.join(RES, "freelight.ico"),
             [app_icon(n) for n in (256, 128, 64, 48, 40, 32, 24, 20, 16)])
    save_ico(os.path.join(RES, "tray.ico"), [tray_icon(n) for n in (64, 48, 40, 32, 24, 20, 16)])
    app_icon(512).save(os.path.join(RES, "freelight-512.png"))
    os.makedirs(os.path.join(RES, "icons"), exist_ok=True)
    for n in (16, 22, 24, 32, 48, 64, 128, 256):
        app_icon(n).save(os.path.join(RES, "icons", f"freelight-{n}.png"), optimize=True)
    store_icons(os.path.join(ROOT, "store", "Assets"))
    print("icons written to", RES)


if __name__ == "__main__":
    main()
