#!/usr/bin/python3
"""Clear "liquid glass" picture for the top bar: the wallpaper seen through a
thick piece of clear glass. No white tint: the middle is see-through, the
rounded edge bends the picture like a lens, and light catches the rim.

    liquid.py bar [WALLPAPER]    makes two pictures in ~/.cache/liquid:
        wallpaper.png   the wallpaper with the glass already painted in, so the
                        wallpaper's own animation sweeps through the bar too
        bar-next.png    only the glass; wallpaper-picker.sh renames it to
                        bar.png when that animation is done
"""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter, ImageOps

WALL = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser("~/Pictures/wallpaper.jpg")
SCREEN = (1366, 768)
# x, y, width, height, corner radius (margins and height in waybar's config)
PLACES = {"bar": (12, 8, 1342, 36, 18)}
OUT = (os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")) + "/liquid"
EDGE = 13          # how wide the rounded edge of the glass is
BEND = 26          # how far the edge bends the picture
FRINGE = 0.10      # tiny rainbow at the edge (red bends less, blue more)
SOFT = 0.9         # blur, just enough to calm grain behind the text
COLOR = 1.18       # colors a bit richer through the glass
DIM = 1.00         # a touch darker, for depth (1 = off)
LIGHTEST = 0.58    # darkens the glass only where it's brighter than this, so
                   # white text stays readable on bright wallpapers
RIM = 0.85         # strength of the light on the rim
S = 3              # drawn 3x bigger, then shrunk, for smooth edges


def main(kind):
    x0, y0, w, h, r = PLACES[kind]
    os.makedirs(OUT, exist_ok=True)
    plain = ImageOps.fit(Image.open(WALL).convert("RGB"), SCREEN, Image.LANCZOS)
    # only the part around the glass is needed, 3x bigger
    m = BEND + 10
    left, top = max(x0 - m, 0), max(y0 - m, 0)
    right, bottom = min(x0 + w + m, SCREEN[0]), min(y0 + h + m, SCREEN[1])
    wall = plain.crop((left, top, right, bottom)).resize(((right - left) * S, (bottom - top) * S), Image.BICUBIC)
    wall = np.asarray(wall.filter(ImageFilter.GaussianBlur(SOFT * S))).astype(np.float32) / 255

    # distance to the edge (d, inwards) and which way the edge faces (nx, ny)
    py, px = np.mgrid[0:h * S, 0:w * S].astype(np.float32)
    px, py = (px + .5) / S, (py + .5) / S
    qx, qy = np.abs(px - w / 2) - (w / 2 - r), np.abs(py - h / 2) - (h / 2 - r)
    ox, oy = np.maximum(qx, 0), np.maximum(qy, 0)
    far = np.hypot(ox, oy)
    d = r - far - np.minimum(np.maximum(qx, qy), 0)
    corner = far > 1e-4
    nx = np.where(corner, ox / np.maximum(far, 1e-4), qx > qy) * np.sign(px - w / 2)
    ny = np.where(corner, oy / np.maximum(far, 1e-4), qx <= qy) * np.sign(py - h / 2)

    # the edge is a quarter circle: steepest, so bending most, at the very rim
    t = np.clip(1 - d / EDGE, 0, 1)
    bend = BEND * (1 - np.sqrt(np.clip(1 - t * t, 0, 1)))

    def look(channel, amount):
        sx = np.clip((x0 - left + px - nx * bend * amount) * S, 0, wall.shape[1] - 1).astype(int)
        sy = np.clip((y0 - top + py - ny * bend * amount) * S, 0, wall.shape[0] - 1).astype(int)
        return wall[sy, sx, channel]

    rgb = np.stack([look(0, 1 - FRINGE), look(1, 1), look(2, 1 + FRINGE)], -1)
    gray = (rgb @ np.array([.2126, .7152, .0722], np.float32))[..., None]
    rgb = np.clip(gray + (rgb - gray) * COLOR, 0, 1)
    light = Image.fromarray((gray[..., 0] * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(14 * S))
    light = np.asarray(light).astype(np.float32)[..., None] / 255
    rgb *= np.minimum(DIM, LIGHTEST / np.maximum(light, 1e-3))

    # shade just inside the rim gives thickness
    shade = np.exp(-((d - 3.5) / 2.5) ** 2) * (0.06 + 0.08 * np.clip(ny, 0, 1))
    rgb *= (1 - shade)[..., None]

    # light from the upper left; it leaves again at the lower right
    facing = nx * -0.45 + ny * -0.89
    glint = np.clip(facing, 0, 1) ** 1.5 + 0.55 * np.clip(-facing, 0, 1) ** 2.5 + 0.10
    line = np.clip(1.25 - np.abs(d - 0.7) / 0.8, 0, 1)
    shine = (line * glint * RIM)[..., None]
    rgb = rgb + (1 - rgb) * np.clip(shine, 0, 1)

    alpha = np.clip(d * S + .5, 0, 1)[..., None]
    pic = np.concatenate([rgb * alpha, alpha], -1).reshape(h, S, w, S, 4).mean((1, 3))
    pic[..., :3] /= np.maximum(pic[..., 3:], 1e-4)
    glass = Image.fromarray((np.clip(pic, 0, 1) * 255).round().astype(np.uint8), "RGBA")
    plain.paste(glass, (x0, y0), glass)
    for image, name in ((glass, f"{kind}-next.png"), (plain, "wallpaper.png")):
        tmp = f"{OUT}/{name}.{os.getpid()}"
        image.save(tmp, "PNG", compress_level=1)
        os.replace(tmp, f"{OUT}/{name}")


if len(sys.argv) < 2 or sys.argv[1] not in PLACES:
    sys.exit("usage: liquid.py " + "|".join(PLACES) + " [WALLPAPER]")
main(sys.argv[1])
