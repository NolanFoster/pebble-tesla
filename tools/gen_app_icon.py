#!/usr/bin/env python3
"""Generate the Style A ("Tesla Automotive") app launcher & store icons.

Two outputs drawn from one sleek Model 3/Y fastback silhouette:
  resources/images/menu_icon.png   25x25  white fastback with crisp black halo
                                          outline on transparent bg (reads on
                                          both dark and light Pebble launchers)
  store/icon.png                   144x144 sleek white fastback with subtle
                                          vertical shadow on crimson gradient
                                          squircle (app store listing icon)

Run from the repo root:
    uv run --with Pillow python3 tools/gen_app_icon.py
"""

import math
import os
from PIL import Image, ImageDraw

WHITE = (255, 255, 255, 255)
BLACK = (0, 0, 0, 255)
CLEAR = (0, 0, 0, 0)

ROOT = os.path.join(os.path.dirname(__file__), "..")
IMG_DIR = os.path.join(ROOT, "resources", "images")
STORE_DIR = os.path.join(ROOT, "store")


def render_sleek_car_emblem(B_sz, fill=WHITE, glass_color=CLEAR, wheel_cut=CLEAR):
    img = Image.new("RGBA", (B_sz, B_sz), CLEAR)
    d = ImageDraw.Draw(img)

    def p(x, y):
        return (x * B_sz, y * B_sz)

    body = [
        p(0.08, 0.62),
        p(0.08, 0.55),
        p(0.13, 0.49),
        p(0.30, 0.46),
        p(0.45, 0.32),
        p(0.62, 0.315),
        p(0.84, 0.45),
        p(0.92, 0.48),
        p(0.93, 0.58),
        p(0.91, 0.63),
    ]
    d.polygon(body, fill=fill)

    glass = [
        p(0.34, 0.455),
        p(0.465, 0.35),
        p(0.615, 0.348),
        p(0.79, 0.455),
    ]
    d.polygon(glass, fill=glass_color)
    d.line([p(0.545, 0.345), p(0.56, 0.46)], fill=fill, width=max(2, int(B_sz * 0.022)))

    for cx in (0.275, 0.745):
        r_well = 0.098
        d.ellipse((p(cx - r_well, 0.625 - r_well)[0], p(cx - r_well, 0.625 - r_well)[1],
                   p(cx + r_well, 0.625 + r_well)[0], p(cx + r_well, 0.625 + r_well)[1]),
                  fill=wheel_cut)
        r_tire = 0.074
        d.ellipse((p(cx - r_tire, 0.630 - r_tire)[0], p(cx - r_tire, 0.630 - r_tire)[1],
                   p(cx + r_tire, 0.630 + r_tire)[0], p(cx + r_tire, 0.630 + r_tire)[1]),
                  fill=fill)
        r_hub = 0.032
        d.ellipse((p(cx - r_hub, 0.630 - r_hub)[0], p(cx - r_hub, 0.630 - r_hub)[1],
                   p(cx + r_hub, 0.630 + r_hub)[0], p(cx + r_hub, 0.630 + r_hub)[1]),
                  fill=wheel_cut)

    return img


def add_halo_outline(glyph, bw_px, color=BLACK):
    w, h = glyph.size
    ring = Image.new("RGBA", (w, h), CLEAR)
    edge = Image.new("RGBA", (w, h), color)
    edge.putalpha(glyph.split()[3])
    for ang in range(0, 360, 15):
        dx = int(round(bw_px * math.cos(math.radians(ang))))
        dy = int(round(bw_px * math.sin(math.radians(ang))))
        ring.alpha_composite(edge, (dx, dy))
    ring.alpha_composite(glyph)
    return ring


def draw_gradient_squircle(size, top_rgb, bot_rgb, radius_frac=0.22):
    base = Image.new("RGBA", (size, size), CLEAR)
    grad = Image.new("RGBA", (size, size), CLEAR)
    px = grad.load()
    for y in range(size):
        t = y / max(1, size - 1)
        r = int(round(top_rgb[0] + (bot_rgb[0] - top_rgb[0]) * t))
        g = int(round(top_rgb[1] + (bot_rgb[1] - top_rgb[1]) * t))
        b = int(round(top_rgb[2] + (bot_rgb[2] - top_rgb[2]) * t))
        for x in range(size):
            px[x, y] = (r, g, b, 255)
    mask = Image.new("L", (size, size), 0)
    md = ImageDraw.Draw(mask)
    md.rounded_rectangle((0, 0, size - 1, size - 1), radius=int(size * radius_frac), fill=255)
    base.paste(grad, (0, 0), mask)
    return base


def save(img, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.save(path)


def main():
    # On-watch launcher icon (25x25)
    B_menu = 25 * 12
    menu = render_sleek_car_emblem(B_menu, fill=WHITE, glass_color=BLACK, wheel_cut=BLACK)
    menu = add_halo_outline(menu, int(B_menu * 0.06), BLACK)
    save(menu.resize((25, 25), Image.LANCZOS), os.path.join(IMG_DIR, "menu_icon.png"))

    # Store listing icon (144x144)
    size = 144
    bg = draw_gradient_squircle(size, (238, 34, 62), (168, 12, 34), 0.22)
    car = render_sleek_car_emblem(
        size * 6,
        fill=WHITE,
        glass_color=(188, 18, 42, 255),
        wheel_cut=(178, 16, 39, 255),
    )
    pad = int(size * 0.04)
    car_sm = car.resize((size - pad * 2, size - pad * 2), Image.LANCZOS)
    sh = Image.new("RGBA", car_sm.size, (85, 0, 12, 95))
    sh.putalpha(car_sm.split()[3])
    bg.alpha_composite(sh, (pad, pad + max(3, size // 36)))
    bg.alpha_composite(car_sm, (pad, pad))
    save(bg, os.path.join(STORE_DIR, "icon.png"))

    print("wrote resources/images/menu_icon.png (25x25) and store/icon.png (144x144)")


if __name__ == "__main__":
    main()
