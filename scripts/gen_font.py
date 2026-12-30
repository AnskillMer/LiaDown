#!/usr/bin/env python3
"""Генерация растрового шрифта (ASCII + кириллица) в бинарный атлас assets/font.bin.

Формат LDF1 (little-endian):
  uint32 magic 'LDF1' (=0x3146444C), int32 atlasW, atlasH, count, px,
  float lineH, ascent,
  count записей: uint32 cp, int16 x,y,w,h, float adv, ox, oy,
  atlasW*atlasH байт A8 (яркость глифов).
"""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "assets", "font.bin")
SIZE = 44
ATLAS_W = 1024
PAD = 1

font = ImageFont.truetype(FONT, SIZE)
ascent, descent = font.getmetrics()
lineH = ascent + descent

chars = set(chr(c) for c in range(32, 127))
chars |= set(chr(c) for c in range(0x400, 0x460))
chars |= set("«»–—…•×°№←→↑↓✓✕±")
chars = sorted(chars)

probe = ImageDraw.Draw(Image.new("L", (8, 8), 0))
entries = []
for ch in chars:
    bbox = probe.textbbox((0, 0), ch, font=font, anchor="ls")
    adv = font.getlength(ch)
    x0, y0, x1, y1 = bbox
    entries.append([ch, x0, y0, max(0, x1 - x0), max(0, y1 - y0), adv])

# полочная упаковка по убыванию высоты
order = sorted(range(len(entries)), key=lambda i: -entries[i][4])
x = PAD
y = PAD
rowH = 0
pos = {}
for i in order:
    ch, x0, y0, w, h, adv = entries[i]
    if w == 0 or h == 0:
        pos[i] = (0, 0)
        continue
    if x + w + PAD > ATLAS_W:
        x = PAD
        y += rowH + PAD
        rowH = 0
    pos[i] = (x, y)
    x += w + PAD
    rowH = max(rowH, h)
atlas_h = (y + rowH + PAD + 3) & ~3

atlas = Image.new("L", (ATLAS_W, atlas_h), 0)
ad = ImageDraw.Draw(atlas)
glyphs = []
for i, (ch, x0, y0, w, h, adv) in enumerate(entries):
    gx, gy = pos[i]
    if w > 0 and h > 0:
        ad.text((gx - x0, gy - y0), ch, font=font, fill=255, anchor="ls")
    glyphs.append((ord(ch), gx, gy, w, h, adv, float(x0), float(ascent + y0)))
glyphs.sort(key=lambda g: g[0])

os.makedirs(os.path.dirname(os.path.abspath(OUT)), exist_ok=True)
with open(OUT, "wb") as f:
    f.write(struct.pack("<4s4i", b"LDF1", ATLAS_W, atlas_h, len(glyphs), SIZE))
    f.write(struct.pack("<2f", float(lineH), float(ascent)))
    for cp, gx, gy, w, h, adv, ox, oy in glyphs:
        f.write(struct.pack("<I4h3f", cp, gx, gy, w, h, adv, ox, oy))
    f.write(atlas.tobytes())
print(f"font: {len(glyphs)} glyphs, atlas {ATLAS_W}x{atlas_h}, lineH={lineH}, ascent={ascent}, -> {OUT}")
