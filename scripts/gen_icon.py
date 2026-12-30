#!/usr/bin/env python3
"""Генератор иконки LiaDown (PNG для res/mipmap-*/ic_launcher.png).
Рисуем изометрический воксельный блок на тёмном фоне — без внешних ассетов."""
import os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = 512  # рисуем в 512 и уменьшаем

BG = (17, 21, 30)
ORANGE_TOP = (255, 158, 66)
ORANGE_L = (240, 116, 30)
ORANGE_R = (188, 78, 14)
GREY_TOP = (190, 196, 206)
GREY_L = (132, 140, 152)
GREY_R = (86, 94, 108)


def iso_cube(d, cx, cy, r, top, left, right, outline=None):
    """Куб в изометрии: центр верхней грани (cx, cy), 'радиус' r — половина ширины ромба."""
    h = r * 0.5          # половина высоты ромба
    dth = r * 1.0        # высота боковой грани
    # верхняя грань
    d.polygon([(cx, cy - h), (cx + r, cy), (cx, cy + h), (cx - r, cy)], fill=top)
    # левая грань
    d.polygon([(cx - r, cy), (cx, cy + h), (cx, cy + h + dth), (cx - r, cy + dth)], fill=left)
    # правая грань
    d.polygon([(cx, cy + h), (cx + r, cy), (cx + r, cy + dth), (cx, cy + h + dth)], fill=right)


def make(size):
    im = Image.new("RGB", (S, S), BG)
    d = ImageDraw.Draw(im)
    # лёгкая сетка вокселей на фоне
    for i in range(0, S + 1, 64):
        d.line([(i, 0), (i, S)], fill=(24, 30, 42), width=2)
        d.line([(0, i), (S, i)], fill=(24, 30, 42), width=2)
    # оранжевая подсветка снизу
    for y in range(S):
        k = max(0.0, (y - S * 0.62) / (S * 0.38))
        if k <= 0:
            continue
        row_c = (int(BG[0] + 46 * k * k), int(BG[1] + 20 * k * k), int(BG[2] + 6 * k * k))
        d.line([(0, y), (S, y)], fill=row_c)
    # большой оранжевый блок (как «кувалда/куб»)
    iso_cube(d, 256, 196, 150, ORANGE_TOP, ORANGE_L, ORANGE_R)
    # светлая грань-«молот» на передней стороне
    d.polygon([(256, 196 + 75), (256 + 150, 196), (256 + 150, 196 + 42), (256, 196 + 75 + 42)], fill=(255, 196, 120))
    # маленькие отлетающие кубики
    iso_cube(d, 412, 132, 38, GREY_TOP, GREY_L, GREY_R)
    iso_cube(d, 96, 396, 34, GREY_TOP, GREY_L, GREY_R)
    iso_cube(d, 422, 372, 26, ORANGE_TOP, ORANGE_L, ORANGE_R)
    return im.resize((size, size), Image.LANCZOS)


def main():
    sizes = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
    for dpi, sz in sizes.items():
        out = os.path.join(ROOT, "res", "mipmap-" + dpi, "ic_launcher.png")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        make(sz).save(out)
        print("иконка:", out, sz)


if __name__ == "__main__":
    main()
