# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
#!/usr/bin/env python3
"""Генерирует сглаженные шрифты (VLW) для TFT_eSPI как C-заголовки в include/fonts/.

Нужны Pillow и fontTools:  pip install pillow fonttools
Запуск из папки firmware:   python tools/make_fonts.py

Формат VLW (как у Processing / TFT_eSPI):
  заголовок: 6 x int32 BE — число глифов, версия(11), размер, 0, ascent, descent
  метрики:   7 x int32 BE на глиф — unicode, высота, ширина, xAdvance, dY, dX, 0
  битмапы:   8-битная альфа, построчно
"""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTFont, TTCollection

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "..", "include", "fonts")

# --- Исходные шрифты (поменяйте пути под свою систему) ---
NOTO = "/usr/share/fonts/opentype/noto/NotoSansCJK-{}.ttc"   # Latin/Cyrillic как Source Sans
FALLBACK = ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 0)  # для ₽

# --- Наборы символов ---
TEXT_CHARS = (
    set(range(0x20, 0x7F))                    # ASCII
    | {0x401, 0x451} | set(range(0x410, 0x450))  # Ёё, А-я
    | {0xB0, 0xAB, 0xBB, 0xB7,                # ° « » ·
       0x2013, 0x2014, 0x2026, 0x2116,        # – — … №
       0x2212, 0x20BD,                        # − ₽
       0x2190, 0x2191, 0x2192, 0x2193, 0x2197, 0x2198,  # ← ↑ → ↓ ↗ ↘
       0x25C0, 0x25B6, 0x2039, 0x203A,                  # ◀ ▶ ‹ ›
       0x25B2, 0x25BC, 0x20AC, 0xA5,                    # ▲ ▼ € ¥
       0xA1, 0xBF, 0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0xDC, 0xD1,   # ¡ ¿ ÁÉÍÓÚÜÑ
       0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xFC, 0xF1}               # áéíóúüñ
)

# --- Что генерировать: имя массива, начертание, размер в px, набор ---
FONTS = [
    ("font_s",    "Regular", 18,  TEXT_CHARS),   # подписи, подвалы, проценты
    ("font_m",    "Regular", 26,  TEXT_CHARS),   # значения, дата, календарь
    ("font_t",    "Medium",  30,  TEXT_CHARS),   # заголовки экранов
]


# --- Нейтральное сглаживание ---
# Дисплей работает в RGB565 (зелёный 6 бит, красный и синий по 5), а TFT_eSPI смешивает
# каналы с разной точностью. Из-за этого часть уровней прозрачности даёт не серый, а
# зеленоватый или розоватый пиксель, и края букв "переливаются". Генератор заменяет
# такие уровни на ближайшие, которые дают чистый серый для основных сочетаний цветов.
NEUTRAL_AA = True
AA_WINDOW = 10            # насколько можно сдвинуть уровень, чтобы сохранить плавность
PALETTE_R5 = {            # серые палитры прошивки, 5-битный красный (как GREY5 в main.cpp)
    "text": 31, "text2": 20, "bg": 0, "card": 4,
}


def _alpha_map():
    def grey(r5):
        return r5, round(r5 * 63 / 31)

    def tint(a, fg, bg):  # как TFT_eSPI::alphaBlend, отклонение от нейтрали
        (fr, fg6), (br, bg6) = grey(fg), grey(bg)
        r = br + ((fr - br) * (a >> 2) >> 6)
        g = bg6 + ((fg6 - bg6) * a >> 8)
        return abs(g - r * 63 / 31)

    P = PALETTE_R5
    score = [2 * tint(a, P["text"], P["bg"]) + 2 * tint(a, P["text"], P["card"])
             + tint(a, P["text2"], P["bg"]) + tint(a, P["text2"], P["card"]) for a in range(256)]
    amap = []
    for a in range(256):
        if a in (0, 255):
            amap.append(a)
            continue
        cands = range(max(1, a - AA_WINDOW), min(254, a + AA_WINDOW) + 1)
        amap.append(min(cands, key=lambda c: (round(score[c], 3), abs(c - a))))
    return bytes(amap)


ALPHA_MAP = _alpha_map() if NEUTRAL_AA else bytes(range(256))


def load(path, index, size):
    if not os.path.exists(path):                  # нет Noto на этой машине — берём DejaVu
        path, index = FALLBACK[0], FALLBACK[1]
    font = ImageFont.truetype(path, size, index=index)
    tt = TTCollection(path).fonts[index] if path.endswith(".ttc") else TTFont(path)
    return font, set(tt.getBestCmap())


def build_vlw(weight, size, chars):
    main, main_cmap = load(NOTO.format(weight), 0, size)
    fb, fb_cmap = load(FALLBACK[0], FALLBACK[1], size)

    glyphs = []
    for cp in sorted(chars):
        if cp in main_cmap:
            f = main
        elif cp in fb_cmap:
            f = fb
        else:
            print(f"  ! нет глифа U+{cp:04X}", file=sys.stderr)
            continue

        ch = chr(cp)
        adv = round(f.getlength(ch))
        if cp == 0x20:
            glyphs.append(dict(cp=cp, w=0, h=0, adv=adv, dy=0, dx=0, bmp=b""))
            continue

        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = x1 - x0, y1 - y0
        img = Image.new("L", (max(w, 1), max(h, 1)), 0)
        ImageDraw.Draw(img).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
        glyphs.append(dict(cp=cp, w=w, h=h, adv=adv, dy=-y0, dx=x0,
                           bmp=img.tobytes()[: w * h].translate(ALPHA_MAP) if w and h else b""))

    # Табличные цифры: одинаковая ширина, чтобы числа и часы не "прыгали"
    digits = [g for g in glyphs if 0x30 <= g["cp"] <= 0x39]
    if digits:
        m = max(g["adv"] for g in digits)
        for g in digits:
            g["dx"] += (m - g["adv"]) // 2
            g["adv"] = m

    inked = [g for g in glyphs if g["h"]]
    ascent = max(g["dy"] for g in inked)
    descent = max(max(g["h"] - g["dy"] for g in inked), 0)

    for g in glyphs:
        assert g["w"] <= 255 and g["h"] <= 255 and g["adv"] <= 255, f"глиф U+{g['cp']:04X} слишком большой"
        assert -128 <= g["dx"] <= 127

    out = bytearray(struct.pack(">6i", len(glyphs), 11, size, 0, ascent, descent))
    for g in glyphs:
        out += struct.pack(">7i", g["cp"], g["h"], g["w"], g["adv"], g["dy"], g["dx"], 0)
    for g in glyphs:
        out += g["bmp"]
    return bytes(out), len(glyphs), ascent, descent


def write_header(name, data, note, ascent, descent):
    path = os.path.join(OUT_DIR, f"{name}.h")
    with open(path, "w", encoding="utf-8") as f:
        f.write("// Сгенерировано tools/make_fonts.py — не редактировать вручную\n")
        f.write(f"// {note}\n#pragma once\n#include <Arduino.h>\n\n")
        f.write(f"constexpr int {name}_ascent = {ascent};   // от верха строки до базовой линии, px\n")
        f.write(f"constexpr int {name}_height = {ascent + descent};   // высота строки, px\n\n")
        f.write(f"const uint8_t {name}[] PROGMEM = {{\n")
        for i in range(0, len(data), 24):
            f.write("  " + ",".join(f"0x{b:02X}" for b in data[i:i + 24]) + ",\n")
        f.write("};\n")
    return path


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    total = 0
    for name, weight, size, chars in FONTS:
        data, n, asc, desc = build_vlw(weight, size, chars)
        note = f"Noto Sans {weight} {size}px, {n} глифов, ascent {asc}, descent {desc}"
        write_header(name, data, note, asc, desc)
        total += len(data)
        print(f"{name:10s} {note}, {len(data) / 1024:.1f} КБ")
    print(f"Итого во flash: {total / 1024:.1f} КБ")


if __name__ == "__main__":
    main()
