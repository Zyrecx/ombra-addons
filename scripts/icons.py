# Draws the add-ons' pictures (<add-on>/icon.png) in the style of Ombra's mark: white shapes with a
# soft light on near-black. They fill the square; Ombra rounds the corners. The README's copies
# (docs/img/<add-on>.png) are small and already rounded. Needs numpy and Pillow.
#   py scripts/icons.py
import pathlib

import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
N, SIZE = 1536, 512  # drawn at N, saved at SIZE
README_SIZE = 192
UNIT = 100 / N       # the shapes' coordinates run 0 to 100
Y, X = np.mgrid[0:N, 0:N].astype(np.float32) * UNIT
INK, DARK = (232, 233, 239), (17, 17, 20)


# Shapes as signed distances: negative inside.
def disc(x, y, r):
    return np.hypot(X - x, Y - y) - r


def box(x, y, w, h, r):
    dx, dy = np.abs(X - x) - w / 2 + r, np.abs(Y - y) - h / 2 + r
    return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) - r


def capsule(x0, y0, x1, y1, r):
    vx, vy = x1 - x0, y1 - y0
    t = np.clip(((X - x0) * vx + (Y - y0) * vy) / (vx * vx + vy * vy), 0, 1)
    return np.hypot(X - x0 - t * vx, Y - y0 - t * vy) - r


def join(a, b, k):  # a union whose inner corners are rounded
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b * (1 - h) + a * h - k * h * (1 - h)


def cover(d):
    return np.clip(0.5 - d / UNIT, 0, 1)


def light(d, strength=0.5, reach=5):
    return strength * np.exp(-np.maximum(d, 0) / reach)


def draw(name, layers):
    k = np.clip(np.hypot(X - 50, Y - 42) / 72, 0, 1)[..., None]
    image = np.array((30, 30, 35)) * (1 - k) + np.array((11, 11, 13)) * k
    for alpha, color in layers:
        image = image * (1 - alpha[..., None]) + np.array(color) * alpha[..., None]
    picture = Image.fromarray(np.clip(image, 0, 255).round().astype("uint8"), "RGB")
    picture = picture.resize((SIZE, SIZE), Image.LANCZOS)
    picture.save(ROOT / name / "icon.png", optimize=True)
    corners = Image.fromarray((cover(box(50, 50, 100, 100, 22)) * 255).round().astype("uint8"), "L")
    picture.putalpha(corners.resize((SIZE, SIZE), Image.LANCZOS))
    picture.resize((README_SIZE, README_SIZE), Image.LANCZOS).save(ROOT / "docs" / "img" / f"{name}.png", optimize=True)


# A controller.
grips = np.minimum(capsule(27, 52, 22, 67, 9.5), capsule(73, 52, 78, 67, 9.5))
pad = join(box(50, 45, 66, 32, 16), grips, 10)
cross = np.minimum(box(34, 45, 15, 5, 1.8), box(34, 45, 5, 15, 1.8))
buttons = np.minimum(disc(61, 49.5, 3.6), disc(69.5, 41, 3.6))
draw("game-events", [(light(pad), INK), (cover(pad), INK), (cover(np.minimum(cross, buttons)), DARK)])

# A ball and the places it was.
trail = [(alpha * cover(disc(x, 50, 21)), INK) for x, alpha in ((30, 0.22), (42, 0.32), (54, 0.45), (66, 1))]
draw("motion-blur", [(light(disc(66, 50, 21)), INK), *trail])

# A gauge: an arc open at the bottom, and its needle.
angle = np.degrees(np.arctan2(X - 50, 56 - Y))  # 0 is up, clockwise
ends = np.minimum(disc(50 - 30 * np.sin(np.radians(115)), 56 - 30 * np.cos(np.radians(115)), 5),
                  disc(50 + 30 * np.sin(np.radians(115)), 56 - 30 * np.cos(np.radians(115)), 5))
arc = np.minimum(np.where(np.abs(angle) <= 115, np.abs(np.hypot(X - 50, Y - 56) - 30) - 5, 1e3), ends)
needle = np.minimum(disc(50, 56, 7), capsule(50, 56, 63, 39, 3.2))
draw("performance", [(light(arc), INK), (0.45 * cover(arc), INK), (cover(np.maximum(arc, X - 50 - (56 - Y) * 0.76)), INK), (cover(needle), INK)])

# A note over how far the song is.
heads = np.minimum(disc(36, 58, 8.5), disc(63, 53, 8.5))
stems = np.minimum(capsule(42, 57, 42, 32, 2.6), capsule(69, 52, 69, 27, 2.6))
bend = np.maximum(np.abs(X - 55.5) - 14.1, np.abs(Y - 27 + (X - 55.5) * 0.185) - 4)
beam = np.where(bend > 0, np.hypot(np.maximum(np.abs(X - 55.5) - 14.1, 0), np.maximum(np.abs(Y - 27 + (X - 55.5) * 0.185) - 4, 0)), bend) - 2
note = np.minimum(np.minimum(heads, stems), beam)
# Thin shapes close together catch each other's light: less of it.
draw("mini-player", [(light(note, 0.3, 4), INK), (cover(note), INK), (0.32 * cover(capsule(24, 80, 76, 80, 3)), INK), (cover(capsule(24, 80, 52, 80, 3)), INK)])
