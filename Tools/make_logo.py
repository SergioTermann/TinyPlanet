"""Draws the Tiny Planet app icon and launch screen (original artwork).

A small sunset planet - ocean, green land, a white villa and a palm tree on top - with a
cream orbit ring, against a dusk sky. Rendered at 4x and scaled down for clean edges.

Usage: python3 -I Tools/make_logo.py <project dir> [Roboto-Black.ttf from Engine/Content/Slate/Fonts]
"""
import json
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

SS = 4  # supersampling


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(len(a)))


def vertical_gradient(w, h, stops):
    """stops: [(t, (r,g,b)), ...] top to bottom"""
    ys = np.linspace(0.0, 1.0, h)
    out = np.zeros((h, w, 3), dtype=np.float32)
    for i in range(len(stops) - 1):
        t0, c0 = stops[i]
        t1, c1 = stops[i + 1]
        m = (ys >= t0) & (ys <= t1)
        k = ((ys[m] - t0) / max(t1 - t0, 1e-6))[:, None]
        out[m, :, :] = (np.array(c0) * (1 - k) + np.array(c1) * k)[:, None, :]
    return Image.fromarray(out.clip(0, 255).astype(np.uint8), "RGB")


def radial_alpha(w, h, cx, cy, r, inner=1.0, outer=0.0, power=1.6):
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / max(r, 1)
    a = np.clip(1.0 - d, 0.0, 1.0) ** power
    return Image.fromarray((np.clip(outer + (inner - outer) * a, 0, 1) * 255).astype(np.uint8), "L")


def paste_color(base, color, mask):
    layer = Image.new("RGB", base.size, color)
    base.paste(layer, (0, 0), mask)


def circle_mask(size, cx, cy, r):
    m = Image.new("L", size, 0)
    ImageDraw.Draw(m).ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    return m


def draw_scene(W, H, planet_c, planet_r, stars=True, seed=7):
    """Returns an RGB image of the full artwork at (W, H)."""
    img = vertical_gradient(W, H, [
        (0.00, (18, 22, 58)),
        (0.38, (64, 46, 120)),
        (0.68, (196, 96, 128)),
        (1.00, (255, 178, 118)),
    ])
    cx, cy = planet_c
    R = planet_r

    # stars in the upper sky
    if stars:
        rng = np.random.default_rng(seed)
        d = ImageDraw.Draw(img)
        for _ in range(int(W * H / (W * 18))):
            x = rng.uniform(0, W)
            y = rng.uniform(0, H * 0.5)
            if (x - cx) ** 2 + (y - cy) ** 2 < (R * 1.35) ** 2:
                continue
            s = rng.uniform(0.6, 1.6) * W / 1024
            a = int(rng.uniform(120, 255) * (1 - y / (H * 0.55)))
            d.ellipse((x - s, y - s, x + s, y + s), fill=(255, 244, 228) if a > 0 else None)

    # glow behind the planet (warm, from the setting sun)
    glow = radial_alpha(W, H, cx, cy, R * 1.75, inner=0.55, power=2.2)
    paste_color(img, (255, 196, 140), glow)

    # orbit ring geometry: an ellipse tilted by -16 degrees
    tilt = math.radians(-16)
    ra, rb = R * 1.62, R * 0.42
    ring_w = max(2, int(R * 0.075))

    def draw_ring(front, color):
        # an ellipse outline drawn upright, then turned by the tilt; front = the lower half
        layer = Image.new("L", (W, H), 0)
        ImageDraw.Draw(layer).ellipse((cx - ra, cy - rb, cx + ra, cy + rb), outline=255, width=ring_w)
        half = Image.new("L", (W, H), 0)
        hd = ImageDraw.Draw(half)
        if front:
            hd.rectangle((0, cy, W, H), fill=255)
        else:
            hd.rectangle((0, 0, W, cy), fill=255)
        layer = Image.fromarray(np.minimum(np.array(layer), np.array(half)))
        layer = layer.rotate(math.degrees(-tilt), resample=Image.BICUBIC, center=(cx, cy))
        paste_color(img, color, layer)

    # back half of the ring (behind the planet)
    draw_ring(False, (238, 214, 190))

    # ---- the planet ----
    pm = circle_mask((W, H), cx, cy, R)
    ocean = vertical_gradient(W, H, [(0.0, (70, 196, 214)), (1.0, (26, 92, 168))])
    # the gradient spans the image; re-map so it spans the planet
    ocean = ocean.crop((0, 0, W, H))
    oc = Image.new("RGB", (W, H))
    band = vertical_gradient(1, int(2 * R) + 2, [(0.0, (84, 206, 220)), (0.55, (40, 140, 196)), (1.0, (24, 70, 150))])
    band = band.resize((W, int(2 * R) + 2))
    oc.paste(band, (0, int(cy - R)))
    img.paste(oc, (0, 0), pm)

    # land: soft blobs, clipped to the planet
    land = Image.new("L", (W, H), 0)
    ld = ImageDraw.Draw(land)
    blobs = [
        (-0.55, -0.62, 0.62, 0.34), (-0.05, -0.86, 0.75, 0.28), (0.55, -0.45, 0.42, 0.3),
        (-0.75, 0.05, 0.32, 0.38), (0.35, 0.28, 0.5, 0.26), (-0.25, 0.62, 0.38, 0.18),
    ]
    for bx, by, bw, bh in blobs:
        x0, y0 = cx + (bx - bw) * R, cy + (by - bh) * R
        ld.ellipse((x0, y0, x0 + 2 * bw * R, y0 + 2 * bh * R), fill=255)
    land = land.filter(ImageFilter.GaussianBlur(R * 0.012))
    land = Image.fromarray(np.minimum(np.array(land), np.array(pm)))
    lg = Image.new("RGB", (W, H))
    lband = vertical_gradient(1, int(2 * R) + 2, [(0.0, (150, 214, 110)), (0.5, (88, 168, 86)), (1.0, (52, 122, 78))])
    lg.paste(lband.resize((W, int(2 * R) + 2)), (0, int(cy - R)))
    img.paste(lg, (0, 0), land)
    # a sandy shore around the land
    shore = land.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(R * 0.01))
    shore = Image.fromarray(np.clip(np.array(shore).astype(np.int32) - np.array(land), 0, 255).astype(np.uint8))
    shore = Image.fromarray(np.minimum(np.array(shore), np.array(pm)))
    paste_color(img, (246, 222, 170), shore)

    # night side: shade toward the lower right
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    lx, ly = -0.62, -0.78  # light from upper left
    nx, ny = (xx - cx) / R, (yy - cy) / R
    lit = np.clip((nx * lx + ny * ly) * 0.75 + 0.55, 0, 1)
    shade = np.clip((0.55 - lit) * 1.15, 0, 0.62) * (np.array(pm) / 255.0)
    paste_color(img, (14, 18, 52), Image.fromarray((shade * 255).astype(np.uint8)))
    # warm rim light on the lit edge
    rim_d = np.sqrt(nx ** 2 + ny ** 2)
    rim = np.clip((rim_d - 0.86) / 0.14, 0, 1) * np.clip(lit - 0.45, 0, 1) * 1.4 * (np.array(pm) / 255.0)
    paste_color(img, (255, 226, 176), Image.fromarray((np.clip(rim, 0, 1) * 255).astype(np.uint8)))
    # thin atmosphere halo
    halo = radial_alpha(W, H, cx, cy, R * 1.08, inner=1.0, power=0.5)
    halo = Image.fromarray((np.clip(np.array(halo).astype(np.float32) - 0, 0, 255) * (1 - np.array(pm) / 255.0) * 0.0).astype(np.uint8))

    # ---- the little world on top: villa + palm tree, standing on the curve ----
    def on_surface(angle_deg, h=0.0):
        a = math.radians(angle_deg)
        return cx + math.cos(a) * (R + h), cy + math.sin(a) * (R + h)

    def rotated_poly(points, origin, angle_deg):
        a = math.radians(angle_deg)
        ox, oy = origin
        return [(ox + x * math.cos(a) - y * math.sin(a), oy + x * math.sin(a) + y * math.cos(a)) for x, y in points]

    d = ImageDraw.Draw(img)
    # villa at -98 deg (just left of the top)
    ang = -104
    base = on_surface(ang, -R * 0.03)
    up = ang + 90  # rotation so local -y points away from the centre
    s = R / 250.0
    walls = [(-62 * s, 0), (62 * s, 0), (62 * s, -58 * s), (-62 * s, -58 * s)]
    upper = [(-20 * s, -58 * s), (58 * s, -58 * s), (58 * s, -100 * s), (-20 * s, -100 * s)]
    roof1 = [(-72 * s, -56 * s), (72 * s, -56 * s), (72 * s, -64 * s), (-72 * s, -64 * s)]
    roof2 = [(-28 * s, -98 * s), (68 * s, -98 * s), (68 * s, -107 * s), (-28 * s, -107 * s)]
    d.polygon(rotated_poly(walls, base, up), fill=(250, 246, 238))
    d.polygon(rotated_poly(upper, base, up), fill=(240, 234, 224))
    d.polygon(rotated_poly(roof1, base, up), fill=(54, 58, 78))
    d.polygon(rotated_poly(roof2, base, up), fill=(54, 58, 78))
    for wx0, wy0, wx1, wy1 in [(-50, -42, -14, -10), (4, -42, 48, -10), (-6, -92, 46, -70)]:
        d.polygon(rotated_poly([(wx0 * s, wy0 * s), (wx1 * s, wy0 * s), (wx1 * s, wy1 * s), (wx0 * s, wy1 * s)], base, up),
                  fill=(255, 200, 112))
    # timber accent panel
    d.polygon(rotated_poly([(-62 * s, -58 * s), (-50 * s, -58 * s), (-50 * s, 0), (-62 * s, 0)], base, up), fill=(196, 132, 84))

    # palm tree at -66 deg
    ang = -70
    base = on_surface(ang, -R * 0.01)
    up = ang + 90
    trunk = []
    for i in range(13):
        t = i / 12
        trunk.append((math.sin(t * 1.3) * 16 * s, -t * 112 * s))
    tw = max(2, int(9 * s))
    d.line(rotated_poly(trunk, base, up), fill=(120, 84, 58), width=tw * 2, joint="curve")
    top = trunk[-1]
    fronds = [(-98, 30), (-76, 54), (-36, 64), (36, 62), (78, 52), (100, 28), (-58, -4), (56, -6)]
    for k, (dx, droop) in enumerate(fronds):
        leaf = []
        for i in range(13):
            t = i / 12
            leaf.append((top[0] + dx * s * t, top[1] + (droop * t * t - 40 * math.sin(t * math.pi * 0.85)) * s))
        pts = rotated_poly(leaf, base, up)
        col = (70, 170, 96) if k % 2 else (96, 196, 108)
        # tapered: thick at the crown, thin at the tip
        for i in range(len(pts) - 1):
            wdt = max(2, int((15 - 11 * i / (len(pts) - 1)) * s))
            d.line([pts[i], pts[i + 1]], fill=col, width=wdt)
    cr = 9 * s
    tp = rotated_poly([top], base, up)[0]
    d.ellipse((tp[0] - cr, tp[1] - cr, tp[0] + cr, tp[1] + cr), fill=(92, 120, 64))

    # front half of the ring (over the planet)
    draw_ring(True, (252, 236, 214))

    # a small moon, top right
    mx, my, mr = W * 0.20, H * 0.17, R * 0.1
    paste_color(img, (255, 236, 200), radial_alpha(W, H, mx, my, mr * 3.2, inner=0.45, power=2.4))
    paste_color(img, (255, 244, 222), circle_mask((W, H), mx, my, mr))
    return img


def make_icon(size):
    W = H = 1024 * SS
    img = draw_scene(W, H, (W * 0.5, H * 0.60), W * 0.33)
    return img.resize((size, size), Image.LANCZOS)


def make_launch(w, h, font_path):
    from PIL import ImageFont
    W, H = w * 2, h * 2
    img = draw_scene(W, H, (W * 0.3, H * 0.6), H * 0.3, seed=11)
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(font_path, int(H * 0.115))
    text = "TINY PLANET"
    spacing = H * 0.012
    widths = [d.textlength(ch, font=font) for ch in text]
    total = sum(widths) + spacing * (len(text) - 1)
    x = W * 0.75 - total / 2
    y = H * 0.40
    # soft shadow, then the cream letters
    shadow = Image.new("L", (W, H), 0)
    sd = ImageDraw.Draw(shadow)
    xx = x
    for ch, cw in zip(text, widths):
        sd.text((xx, y + H * 0.008), ch, font=font, fill=150)
        xx += cw + spacing
    shadow = shadow.filter(ImageFilter.GaussianBlur(H * 0.008))
    paste_color(img, (24, 16, 48), shadow)
    xx = x
    for ch, cw in zip(text, widths):
        d.text((xx, y), ch, font=font, fill=(255, 242, 222))
        xx += cw + spacing
    # an orbit swash under the name, in the ring's cream
    bb = d.textbbox((x, y), text, font=font)
    ly = bb[3] + H * 0.035
    d.rounded_rectangle((x + total * 0.18, ly, x + total * 0.82, ly + H * 0.008), radius=H * 0.004, fill=(255, 214, 160))
    return img.resize((w, h), Image.LANCZOS)


def main():
    project = sys.argv[1] if len(sys.argv) > 1 else "."
    # Roboto (Apache 2.0) ships with the engine
    font = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser("~/airsim/UE_5.6/Engine/Content/Slate/Fonts/Roboto-Black.ttf")
    res = os.path.join(project, "Build", "IOS", "Resources")
    icon_dir = os.path.join(res, "Assets.xcassets", "AppIcon.appiconset")
    os.makedirs(icon_dir, exist_ok=True)
    big = make_icon(1024)
    big.save(os.path.join(icon_dir, "Icon1024.png"))
    entries = [
        ("60x60", "iphone", "2x", 120, "IPhoneIcon60@2x.png"),
        ("60x60", "iphone", "3x", 180, "IPhoneIcon60@3x.png"),
        ("76x76", "ipad", "2x", 152, "IPadIcon76@2x.png"),
        ("83.5x83.5", "ipad", "2x", 167, "IPadIcon83.5@2x.png"),
    ]
    images = []
    for size, idiom, scale, px, name in entries:
        big.resize((px, px), Image.LANCZOS).save(os.path.join(icon_dir, name))
        images.append({"size": size, "idiom": idiom, "filename": name, "scale": scale})
    images.append({"size": "1024x1024", "idiom": "ios-marketing", "filename": "Icon1024.png", "scale": "1x"})
    with open(os.path.join(icon_dir, "Contents.json"), "w") as f:
        json.dump({"images": images, "info": {"version": 1, "author": "xcode"}}, f, indent=2)
    with open(os.path.join(res, "Assets.xcassets", "Contents.json"), "w") as f:
        json.dump({"info": {"version": 1, "author": "xcode"}}, f, indent=2)

    gfx = os.path.join(res, "Graphics")
    os.makedirs(gfx, exist_ok=True)
    make_launch(2796, 1290, font).save(os.path.join(gfx, "LaunchScreenIOS.png"))
    print("icon + launch screen written under", res)


if __name__ == "__main__":
    main()
