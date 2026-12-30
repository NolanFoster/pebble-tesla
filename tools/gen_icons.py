#!/usr/bin/env python3
"""Generate the Style A ("Tesla Automotive") icon PNGs for Tesla Control.

Every watch icon is emitted on a unified 24x24 px grid with a 2 px safe margin,
16x supersampled, and hard-thresholded to binary alpha so edges render razor-sharp
on both 64-color (basalt/chalk/emery/gabbro) and 1-bit monochrome (diorite/flint)
Pebble displays. Each icon is emitted in both white (<stem>.png) and black
(<stem>_black.png) polarities so the UI keeps contrast on light car-color themes
and highlighted monochrome menu rows.

Run from the repo root:
    uv run --with Pillow python3 tools/gen_icons.py
"""

import math
import os
from PIL import Image, ImageDraw

ICON = 24
SS = 16
B = ICON * SS
WHITE = (255, 255, 255, 255)
CLEAR = (0, 0, 0, 0)
OUT_DIR = os.path.join(os.path.dirname(__file__), "..", "resources", "images")


def s(v):
    return v * SS


def new_big():
    img = Image.new("RGBA", (B, B), CLEAR)
    return img, ImageDraw.Draw(img)


def finish_crisp(img, out=ICON, thresh=122):
    """Downscale with LANCZOS then hard-threshold alpha for crisp Pebble pixels."""
    sm = img.resize((out, out), Image.LANCZOS)
    px = sm.load()
    w, h = sm.size
    for y in range(h):
        for x in range(w):
            _, _, _, a = px[x, y]
            px[x, y] = (255, 255, 255, 255) if a >= thresh else (0, 0, 0, 0)
    return sm


def darken(img):
    out = Image.new("RGBA", img.size, CLEAR)
    px_s = img.load()
    px_d = out.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            _, _, _, a = px_s[x, y]
            px_d[x, y] = (0, 0, 0, a)
    return out


def save_both(img, stem):
    os.makedirs(OUT_DIR, exist_ok=True)
    img.save(os.path.join(OUT_DIR, stem + ".png"))
    darken(img).save(os.path.join(OUT_DIR, stem + "_black.png"))


def stroke_arc(d, cx, cy, r, start_deg, end_deg, width, color=WHITE, steps=96):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        ang = math.radians(start_deg + (end_deg - start_deg) * t)
        pts.append((s(cx + r * math.cos(ang)), s(cy + r * math.sin(ang))))
    w = int(round(s(width)))
    d.line(pts, fill=color, width=w, joint="curve")
    hr = s(width / 2.0)
    for px, py in (pts[0], pts[-1]):
        d.ellipse((px - hr, py - hr, px + hr, py + hr), fill=color)


def stroke_poly(d, pts, width, color=WHITE, closed=False, caps=True):
    sp = [(s(x), s(y)) for x, y in pts]
    if closed:
        sp.append(sp[0])
    w = int(round(s(width)))
    d.line(sp, fill=color, width=w, joint="curve")
    hr = s(width / 2.0)
    if caps:
        for px, py in sp:
            d.ellipse((px - hr, py - hr, px + hr, py + hr), fill=color)


def draw_tangent_arrowhead(d, cx, cy, r, tip_deg, clockwise, length, half_w, color=WHITE):
    a = math.radians(tip_deg)
    tx, ty = cx + r * math.cos(a), cy + r * math.sin(a)
    dx, dy = (-math.sin(a), math.cos(a)) if clockwise else (math.sin(a), -math.cos(a))
    nx, ny = math.cos(a), math.sin(a)
    tip = (tx + dx * length * 0.55, ty + dy * length * 0.55)
    base_c = (tx - dx * length * 0.45, ty - dy * length * 0.45)
    p1 = (base_c[0] + nx * half_w, base_c[1] + ny * half_w)
    p2 = (base_c[0] - nx * half_w, base_c[1] - ny * half_w)
    d.polygon([(s(p[0]), s(p[1])) for p in (tip, p1, p2)], fill=color)


def draw_swept_blade(cx, cy, angle_deg, r_inner, r_outer, width_tip, width_mid, sweep_deg, fill=WHITE):
    layer = Image.new("RGBA", (B, B), CLEAR)
    d = ImageDraw.Draw(layer)
    steps = 18
    left_edge, right_edge = [], []
    for i in range(steps + 1):
        t = i / steps
        r = r_inner + (r_outer - r_inner) * t
        ang = math.radians(angle_deg + sweep_deg * (t ** 1.15))
        if t < 0.72:
            hw = (width_mid * 0.42) + (width_mid - width_mid * 0.42) * math.sin((t / 0.72) * (math.pi / 2))
        else:
            u = (t - 0.72) / 0.28
            hw = width_tip * math.sqrt(max(0.0, 1.0 - u * u))
        nx, ny = -math.sin(ang), math.cos(ang)
        px, py = cx + r * math.cos(ang), cy + r * math.sin(ang)
        left_edge.append((s(px + nx * hw), s(py + ny * hw)))
        right_edge.append((s(px - nx * hw), s(py - ny * hw)))
    d.polygon(left_edge + list(reversed(right_edge)), fill=fill)
    return layer


def apply_diagonal_slash(img, width=2.1, gap=1.2):
    d = ImageDraw.Draw(img)
    p1, p2 = (s(4.2), s(19.8)), (s(19.8), s(4.2))
    gw = int(round(s(width + gap * 2)))
    lw = int(round(s(width)))
    d.line([p1, p2], fill=CLEAR, width=gw)
    hr_g = s((width + gap * 2) / 2.0)
    for px, py in (p1, p2):
        d.ellipse((px - hr_g, py - hr_g, px + hr_g, py + hr_g), fill=CLEAR)
    d.line([p1, p2], fill=WHITE, width=lw)
    hr = s(width / 2.0)
    for px, py in (p1, p2):
        d.ellipse((px - hr, py - hr, px + hr, py + hr), fill=WHITE)
    return img


def padlock(locked):
    img, d = new_big()
    if locked:
        stroke_arc(d, 12, 8.8, 4.4, 180, 360, 2.2)
        stroke_poly(d, [(7.6, 8.8), (7.6, 12.2)], 2.2)
        stroke_poly(d, [(16.4, 8.8), (16.4, 12.2)], 2.2)
    else:
        stroke_arc(d, 9.8, 7.6, 4.2, 180, 360, 2.2)
        stroke_poly(d, [(5.6, 7.6), (5.6, 11.4)], 2.2)
        stroke_poly(d, [(14.0, 7.6), (14.0, 8.8)], 2.2)
    d.rounded_rectangle((s(4.6), s(10.6), s(19.4), s(21.4)), radius=s(2.4), fill=WHITE)
    d.ellipse((s(10.3), s(13.3), s(13.7), s(16.7)), fill=CLEAR)
    d.polygon([(s(11.1), s(15.6)), (s(12.9), s(15.6)), (s(12.5), s(19.0)), (s(11.5), s(19.0))], fill=CLEAR)
    return finish_crisp(img)


def settings():
    img, d = new_big()
    cx, cy = 12, 12
    for i in range(6):
        a = math.radians(i * 60 - 90)
        nx, ny = -math.sin(a), math.cos(a)
        r0, r1, w0, w1 = 6.2, 9.5, 2.4, 1.85
        pts = [
            (s(cx + r0 * math.cos(a) + nx * w0), s(cy + r0 * math.sin(a) + ny * w0)),
            (s(cx + r1 * math.cos(a) + nx * w1), s(cy + r1 * math.sin(a) + ny * w1)),
            (s(cx + r1 * math.cos(a) - nx * w1), s(cy + r1 * math.sin(a) - ny * w1)),
            (s(cx + r0 * math.cos(a) - nx * w0), s(cy + r0 * math.sin(a) - ny * w0)),
        ]
        d.polygon(pts, fill=WHITE)
    d.ellipse((s(cx - 7.3), s(cy - 7.3), s(cx + 7.3), s(cy + 7.3)), fill=WHITE)
    d.ellipse((s(cx - 3.3), s(cy - 3.3), s(cx + 3.3), s(cy + 3.3)), fill=CLEAR)
    return finish_crisp(img)


def climate(on):
    img, _ = new_big()
    for i in range(3):
        bl = draw_swept_blade(12, 12, -90 + i * 120, 2.2, 9.7, 2.8, 3.3, 44, WHITE)
        img = Image.alpha_composite(img, bl)
    d = ImageDraw.Draw(img)
    d.ellipse((s(9.3), s(9.3), s(14.7), s(14.7)), fill=WHITE)
    d.ellipse((s(10.8), s(10.8), s(13.2), s(13.2)), fill=CLEAR)
    if not on:
        apply_diagonal_slash(img, width=2.1, gap=1.2)
    return finish_crisp(img)


def thermometer(up):
    img, d = new_big()
    d.rounded_rectangle((s(5.8), s(3.0), s(9.2), s(16.0)), radius=s(1.7), fill=WHITE)
    d.ellipse((s(3.8), s(13.6), s(11.2), s(21.0)), fill=WHITE)
    d.rounded_rectangle((s(7.0), s(4.8), s(8.0), s(14.5)), radius=s(0.5), fill=CLEAR)
    d.ellipse((s(5.9), s(15.7), s(9.1), s(18.9)), fill=CLEAR)
    top_y = 6.2 if up else 11.4
    d.rounded_rectangle((s(6.95), s(top_y), s(8.05), s(16.2)), radius=s(0.5), fill=WHITE)
    d.ellipse((s(6.2), s(16.0), s(8.8), s(18.6)), fill=WHITE)
    if up:
        stroke_poly(d, [(13.5, 13.8), (17.2, 9.2), (20.9, 13.8)], 2.3)
    else:
        stroke_poly(d, [(13.5, 10.2), (17.2, 14.8), (20.9, 10.2)], 2.3)
    return finish_crisp(img)


def car_lid(front):
    img, d = new_big()
    y_off = 2.0
    body = [
        (2.2, 16.0 + y_off),
        (2.2, 13.6 + y_off),
        (3.4, 12.2 + y_off),
        (7.4, 11.8 + y_off),
        (10.0, 8.6 + y_off),
        (14.8, 8.6 + y_off),
        (18.0, 11.8 + y_off),
        (21.4, 12.3 + y_off),
        (21.8, 13.8 + y_off),
        (21.6, 16.0 + y_off),
    ]
    d.polygon([(s(x), s(y)) for x, y in body], fill=WHITE)
    win = [
        (8.6, 11.9 + y_off), (10.5, 9.8 + y_off),
        (14.4, 9.8 + y_off), (16.8, 11.9 + y_off),
    ]
    d.polygon([(s(x), s(y)) for x, y in win], fill=CLEAR)
    for wx in (6.5, 17.5):
        wy = 16.0 + y_off
        d.ellipse((s(wx - 2.6), s(wy - 2.6), s(wx + 2.6), s(wy + 2.6)), fill=CLEAR)
        d.ellipse((s(wx - 1.8), s(wy - 1.8), s(wx + 1.8), s(wy + 1.8)), fill=WHITE)
        d.ellipse((s(wx - 0.7), s(wy - 0.7), s(wx + 0.7), s(wy + 0.7)), fill=CLEAR)
    if front:
        d.polygon([(s(2.0), s(11.6 + y_off)), (s(7.6), s(11.4 + y_off)),
                   (s(7.6), s(12.2 + y_off)), (s(2.0), s(13.2 + y_off))], fill=CLEAR)
        stroke_poly(d, [(7.2, 11.4 + y_off), (2.4, 7.2 + y_off)], 2.1)
    else:
        d.polygon([(s(17.8), s(11.5 + y_off)), (s(22.0), s(11.6 + y_off)),
                   (s(22.0), s(13.2 + y_off)), (s(17.8), s(12.2 + y_off))], fill=CLEAR)
        stroke_poly(d, [(17.6, 11.4 + y_off), (21.8, 7.2 + y_off)], 2.1)
    return finish_crisp(img)


def charge():
    img, d = new_big()
    pts = [
        (13.8, 2.4), (6.0, 13.4), (11.6, 13.4),
        (10.0, 21.6), (18.2, 10.4), (12.6, 10.4),
    ]
    d.polygon([(s(x), s(y)) for x, y in pts], fill=WHITE)
    return finish_crisp(img)


def refresh():
    img, d = new_big()
    cx, cy, r = 12, 12.2, 7.2
    stroke_arc(d, cx, cy, r, 40, 312, 2.3)
    draw_tangent_arrowhead(d, cx, cy, r, 318, clockwise=True, length=6.0, half_w=3.8)
    return finish_crisp(img)


def sentry():
    img, d = new_big()
    d.ellipse((s(2.8), s(2.8), s(21.2), s(21.2)), fill=WHITE)
    d.ellipse((s(6.2), s(6.2), s(17.8), s(17.8)), fill=CLEAR)
    d.ellipse((s(8.6), s(8.6), s(15.4), s(15.4)), fill=WHITE)
    d.ellipse((s(12.2), s(9.4), s(14.0), s(11.2)), fill=CLEAR)
    return finish_crisp(img)


def defrost():
    img, d = new_big()
    pts = [(2.6, 13.8), (5.8, 4.6), (18.2, 4.6), (21.4, 13.8)]
    stroke_poly(d, pts, 2.0, closed=True)
    for ax in (7.6, 12.0, 16.4):
        d.line([(s(ax), s(12.2)), (s(ax), s(15.6))], fill=CLEAR, width=int(s(3.4)))
        wave = [(ax, 21.0), (ax + 0.9, 18.2), (ax - 0.9, 15.0), (ax, 11.4)]
        stroke_poly(d, wave, 1.65)
        d.polygon([(s(ax), s(8.2)), (s(ax - 2.0), s(11.6)), (s(ax + 2.0), s(11.6))], fill=WHITE)
    return finish_crisp(img)


def windows():
    img, d = new_big()
    frame = [(4.0, 18.8), (4.0, 10.6), (11.2, 4.2), (20.0, 4.2), (20.0, 18.8)]
    stroke_poly(d, frame, 2.1, closed=True)
    stroke_poly(d, [(4.5, 13.0), (19.5, 13.0)], 1.9)
    d.rectangle((s(4.0), s(14.0), s(20.0), s(19.0)), fill=WHITE)
    stroke_poly(d, [(12.8, 6.8), (12.8, 10.6)], 1.8)
    d.polygon([(s(12.8), s(12.2)), (s(10.4), s(9.5)), (s(15.2), s(9.5))], fill=WHITE)
    return finish_crisp(img)


def flash():
    img, d = new_big()
    d.pieslice((s(9.6), s(5.2), s(21.6), s(18.8)), start=270, end=90, fill=WHITE)
    d.ellipse((s(12.2), s(5.2), s(18.2), s(18.8)), fill=WHITE)
    d.rectangle((s(12.6), s(5.2), s(15.4), s(18.8)), fill=WHITE)
    stroke_poly(d, [(12.2, 6.2), (12.2, 17.8)], 1.9)
    stroke_poly(d, [(3.2, 8.2), (9.0, 9.6)], 2.0)
    stroke_poly(d, [(2.6, 12.0), (9.0, 12.0)], 2.0)
    stroke_poly(d, [(3.2, 15.8), (9.0, 14.4)], 2.0)
    return finish_crisp(img)


def honk():
    img, d = new_big()
    d.rounded_rectangle((s(2.6), s(9.6), s(6.6), s(14.4)), radius=s(1.2), fill=WHITE)
    d.polygon([(s(6.2), s(10.0)), (s(13.8), s(4.8)), (s(13.8), s(19.2)), (s(6.2), s(14.0))], fill=WHITE)
    stroke_poly(d, [(5.6, 14.6), (6.6, 18.8)], 2.1)
    stroke_arc(d, 14.2, 12, 3.6, -48, 48, 1.9)
    stroke_arc(d, 14.2, 12, 6.5, -48, 48, 1.9)
    return finish_crisp(img)


def voice():
    img, d = new_big()
    d.rounded_rectangle((s(8.6), s(2.8), s(15.4), s(13.4)), radius=s(3.4), fill=WHITE)
    stroke_arc(d, 12, 10.6, 5.4, 0, 180, 2.0)
    stroke_poly(d, [(12, 16.0), (12, 20.6)], 2.0)
    stroke_poly(d, [(8.6, 20.6), (15.4, 20.6)], 2.0)
    return finish_crisp(img)


def main():
    save_both(padlock(locked=True), "locked")
    save_both(padlock(locked=False), "unlocked")
    save_both(settings(), "settings")
    save_both(climate(on=True), "climate_on")
    save_both(climate(on=False), "climate_off")
    save_both(thermometer(up=True), "temp_up")
    save_both(thermometer(up=False), "temp_down")
    save_both(car_lid(front=True), "frunk")
    save_both(car_lid(front=False), "trunk")
    save_both(charge(), "charge")
    save_both(refresh(), "refresh")
    save_both(sentry(), "sentry")
    save_both(defrost(), "defrost")
    save_both(windows(), "windows")
    save_both(flash(), "flash")
    save_both(honk(), "honk")
    save_both(voice(), "voice")
    print("Wrote 34 Style A icons (17 white + 17 black, 24x24 px) to", os.path.normpath(OUT_DIR))


if __name__ == "__main__":
    main()
