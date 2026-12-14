# Flat, clean textures for the cartoon version of the explorer (run before make_human.py with TP_STYLE=toon):
#
#   python3 toon_textures.py        ->  out_toon/gen/{skin,clothes,shoes,face}_diffuse.png
#
# Skin and cloth keep only their broad colour areas (no pores, weave or stubble), in brighter, cleaner colours;
# the face (eyes, brows, mouth) is drawn from scratch the way animation draws it.

import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "blender_user", "extensions", ".user", "blender_org", "mpfb", "data")
GEN = os.path.join(HERE, "out_toon", "gen")
os.makedirs(GEN, exist_ok=True)


def flatten(src, dst, blur, keep, base=None, gamma=1.0, sat=1.0, levels=0):
    """Blurs away the fine detail; `keep` is how much of the remaining colour variation survives around `base`
    (or around the image's own colour when base is None)."""
    im = Image.open(src).convert("RGBA")
    rgb = im.convert("RGB").filter(ImageFilter.GaussianBlur(im.width * blur))
    a = np.asarray(rgb).astype(np.float32) / 255.0
    if base is not None:
        mean = a.reshape(-1, 3).mean(axis=0)
        a = np.asarray(base, np.float32) / 255.0 + (a - mean) * keep
    a = np.clip(a, 0, 1) ** gamma
    grey = a.mean(axis=2, keepdims=True)
    a = np.clip(grey + (a - grey) * sat, 0, 1)
    if levels:
        a = np.round(a * levels) / levels
        a = np.asarray(Image.fromarray((a * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2))).astype(np.float32) / 255.0
    out = Image.fromarray((a * 255).astype(np.uint8)).convert("RGBA")
    out.putalpha(im.getchannel("A"))
    out.save(dst)
    print("wrote", dst)


def clothes(src, dst, jacket=(224, 142, 56)):
    """The outfit sheet (dark jacket, striped shirt, jeans on a black background) as flat cartoon colours: each
    piece keeps only a soft hint of its folds, the grey-black jacket is recoloured, the rest gets brighter."""
    im = Image.open(src).convert("RGB")
    W = im.width
    a = np.asarray(im).astype(np.float32) / 255.0
    mask = (a.mean(axis=2) > 0.02).astype(np.float32)

    def blur(x, r):
        return np.asarray(Image.fromarray((np.clip(x, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(W * r))).astype(np.float32) / 255.0

    def nblur(r):       # blur that does not drag the black background into the pieces
        return blur(a * mask[..., None], r) / np.maximum(blur(mask, r), 1e-3)[..., None]

    soft, fine = nblur(0.012), nblur(0.003)
    base = soft * 0.8 + fine * 0.2
    mx, mn = soft.max(axis=2), soft.min(axis=2)
    sat = (mx - mn) / np.maximum(mx, 1e-3)
    wide = nblur(0.03)                                                    # (worn patches on the jeans are grey too, but small)
    wsat = (wide.max(axis=2) - wide.min(axis=2)) / np.maximum(wide.max(axis=2), 1e-3)
    grey = (np.clip((0.26 - sat) / 0.08, 0, 1) * np.clip((0.3 - wsat) / 0.08, 0, 1))[..., None]      # 1 on the jacket
    lum = base.mean(axis=2, keepdims=True)
    shade = np.clip(0.86 + 0.5 * (lum - 0.25), 0.72, 1.0)
    jk = np.asarray(jacket, np.float32) / 255.0 * shade
    col = np.clip(base, 0, 1) ** 0.7
    g = col.mean(axis=2, keepdims=True)
    col = np.clip(g + (col - g) * 1.3, 0, 1)
    out = col * (1 - grey) + jk * grey
    far = (blur(mask, 0.012) < 0.02)[..., None]
    out = np.where(far, np.asarray(jacket, np.float32) / 255.0 * 0.8, out)
    Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8)).save(dst)
    print("wrote", dst)


def face(dst, iris=(104, 56, 26), glow=(240, 164, 72), line=(30, 24, 34), brow=(34, 36, 58), lip=(128, 56, 50), nose=(206, 142, 120)):
    """The drawn face, one sheet: two eyes in the top half (the one on the viewer's left first), the brows in a
    strip under them, then the mouth and the nose's shadow. Animation eyes: a heavy upper lash line with a flick at the outer corner,
    a tall iris that the lid cuts off, dark at the top and glowing at the bottom, and two highlights that sit on
    the same side in both eyes."""
    S, C = 3, 512                    # supersampling, cell size
    W = 2 * C * S
    im = Image.new("RGBA", (W, W), (0, 0, 0, 0))

    def stroke(d, pts, widths, colour, k):
        left, right = [], []
        for i, (x, y) in enumerate(pts):
            x0, y0 = pts[max(i - 1, 0)]
            x1, y1 = pts[min(i + 1, len(pts) - 1)]
            n = np.array([-(y1 - y0), x1 - x0], np.float64)
            n /= max(np.linalg.norm(n), 1e-9)
            left.append((x + n[0] * widths[i] * k, y + n[1] * widths[i] * k))
            right.append((x - n[0] * widths[i] * k, y - n[1] * widths[i] * k))
        d.polygon(left + right[::-1], fill=colour)

    def eye(ox, oy, side):           # side = +1: the outer corner is on the right of the cell
        k = C * S / 2.2              # cell units -> pixels; the cell spans -1.1 .. 1.1, y up
        cx, cy = ox + C * S / 2, oy + C * S / 2
        P = lambda sx, sy: (cx + side * sx * k, cy - sy * k)
        ss = np.linspace(-0.88, 0.88, 81)
        up = lambda t: 0.60 * (1 - abs(t / 0.88) ** 2.4) ** 0.55 + 0.07 * t
        lo = lambda t: -0.48 * (1 - abs(t / 0.88) ** 2.2) ** 0.6 + 0.07 * t
        white = Image.new("L", (W, W), 0)
        ImageDraw.Draw(white).polygon([P(t, up(t)) for t in ss] + [P(t, lo(t)) for t in ss[::-1]], fill=255)
        layer = Image.new("RGBA", (W, W), (250, 250, 253, 255))
        d = ImageDraw.Draw(layer)
        d.polygon([P(t, up(t)) for t in ss] + [P(t, up(t) - 0.16) for t in ss[::-1]], fill=(206, 212, 232, 255))    # the lid's shadow on the white
        # iris
        ix, iy, rx, ry = 0.02, 0.07, 0.43, 0.60
        box = lambda x, y, a, b: (cx + side * x * k - a * k, cy - y * k - b * k, cx + side * x * k + a * k, cy - y * k + b * k)
        d.ellipse(box(ix, iy, rx, ry), fill=(52, 28, 18, 255))
        for i in range(48):
            t = i / 47.0
            col = tuple(int(iris[c] * (0.6 + 0.4 * t) * (1 - t ** 1.5) + glow[c] * t ** 1.5) for c in range(3)) + (255,)
            a, b = (rx - 0.045) * (1 - 0.5 * t), (ry - 0.045) * (1 - 0.62 * t)
            d.ellipse(box(ix, iy - (ry - 0.045 - b), a, b), fill=col)
        d.ellipse(box(ix, iy + 0.04, 0.15, 0.21), fill=(30, 16, 12, 255))
        d.polygon([P(t, up(t)) for t in ss] + [P(t, up(t) - 0.07) for t in ss[::-1]], fill=(40, 24, 22, 255))        # ... and darker still right under the lash
        hl = lambda x, y, a, b: d.ellipse((cx + x * k - a * k, cy - y * k - b * k, cx + x * k + a * k, cy - y * k + b * k), fill=(255, 255, 255, 255))
        hl(side * ix - 0.17, iy + 0.22, 0.12, 0.15)      # highlights: upper left and lower right for both eyes
        hl(side * ix + 0.17, iy - 0.30, 0.055, 0.065)
        im.paste(layer, (0, 0), white)
        d = ImageDraw.Draw(im)
        # upper lash: a band that thickens towards the outer corner and ends in a flick
        th = lambda t: 0.13 + 0.09 * (t + 0.88) / 1.76      # (heavy: thin lines vanish at the distances the game shows a face from)
        d.polygon([P(t, up(t) + th(t)) for t in ss] + [P(1.07, up(0.88) + 0.27), P(0.90, up(0.88) - 0.07)] + [P(t, up(t) - 0.02) for t in ss[::-1]], fill=line + (255,))
        outer = np.linspace(0.30, 0.86, 30)
        stroke(d, [P(t, lo(t)) for t in outer], [0.022 + 0.034 * (t - 0.30) / 0.56 for t in outer], line + (255,), k)           # lower lid, outer part only
        crease = np.linspace(-0.45, 0.72, 40)
        stroke(d, [P(t, up(t) + th(t) + 0.10) for t in crease], [0.024 * math.sin(math.pi * (t + 0.45) / 1.17) + 0.006 for t in crease], (160, 96, 84, 255), k)

    def curve(ox, oy, w, h, pts3, widths, colour, flip=1):      # a quadratic Bezier stroke in a cell (-1..1, y up)
        (x0, y0), (x1, y1), (x2, y2) = pts3
        ts = np.linspace(0, 1, 60)
        pts = [(ox + w / 2 + flip * ((1 - t) ** 2 * x0 + 2 * t * (1 - t) * x1 + t * t * x2) * w / 2.2,
                oy + h / 2 - ((1 - t) ** 2 * y0 + 2 * t * (1 - t) * y1 + t * t * y2) * h / 2.2) for t in ts]
        stroke(ImageDraw.Draw(im), pts, [widths(t) for t in ts], colour + (255,), h / 2.2)

    eye(0, 0, -1)
    eye(C * S, 0, 1)
    bw = lambda t: 0.60 * (1 - t) ** 0.8 + 0.12          # brows: thick at the nose end, thinning out
    curve(0, C * S, C * S, C * S // 4, ((-0.82, -0.25), (0.05, 0.62), (0.92, 0.05)), bw, brow, flip=-1)
    curve(C * S, C * S, C * S, C * S // 4, ((-0.82, -0.25), (0.05, 0.62), (0.92, 0.05)), bw, brow)
    curve(0, C * S + C * S // 4, C * S, C * S // 4, ((-0.8, 0.25), (0.0, -0.55), (0.8, 0.25)), lambda t: 0.12 + 0.24 * math.sin(math.pi * t), lip)   # a small smile
    curve(C * S, C * S + C * S // 4, C * S, C * S // 4, ((-0.3, 0.3), (0.0, -0.6), (0.3, 0.3)), lambda t: 0.10 + 0.22 * math.sin(math.pi * t), nose)     # the shadow under the tip of the nose
    im = im.resize((2 * C, 2 * C), Image.LANCZOS)
    # colour under the transparent parts, so filtering and mip-maps do not bring in black fringes
    a = np.asarray(im).astype(np.float32)
    al = a[..., 3:4] / 255.0
    rgb, cover = a[..., :3] * al, al.copy()
    for r in (2, 6, 18):
        blur = lambda x: np.asarray(Image.fromarray(np.clip(x, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(np.float32)
        br = np.dstack([blur(rgb[..., c]) for c in range(3)])
        bc = blur(cover[..., 0] * 255.0)[..., None] / 255.0
        fill = br / np.maximum(bc, 1e-3)
        rgb = np.where(cover > 0.02, rgb, fill * (bc > 0.004))
        cover = np.where(cover > 0.02, cover, (bc > 0.004).astype(np.float32))
    out = np.dstack([np.clip(rgb / np.maximum(np.where(al > 0.02, al, 1.0), 1e-3), 0, 255), a[..., 3]]).astype(np.uint8)
    Image.fromarray(out, "RGBA").save(dst)
    print("wrote", dst)


if __name__ == "__main__":
    face(os.path.join(GEN, "face_diffuse.png"))
    flatten(os.path.join(DATA, "skins", "young_asian_male", "young_lightskinned_male_diffuse3.png"), os.path.join(GEN, "skin_diffuse.png"),
            blur=0.01, keep=0.12, base=(248, 210, 186))
    clothes(os.path.join(DATA, "clothes", "male_casualsuit05", "male_casualsuit05_diffuse.png"), os.path.join(GEN, "clothes_diffuse.png"))
    flatten(os.path.join(DATA, "clothes", "shoes04", "shoes04_diffuse.png"), os.path.join(GEN, "shoes_diffuse.png"),
            blur=0.008, keep=1.0, gamma=0.85, sat=1.0)
