#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Оригинальные цифры и пиктограммы. Генерация: python3 tools/make_art.py (Pillow)."""
from math import cos, sin, pi
from pathlib import Path
from itertools import groupby
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
S = 6


class Canvas:
    def __init__(self, w, h):
        self.im = Image.new("L", (w*S, h*S))
        self.draw = ImageDraw.Draw(self.im)

    def box(self, x, y, w, h, r, c=255):
        self.draw.rounded_rectangle((x*S, y*S, (x+w)*S-1, (y+h)*S-1), r*S, c)

    def dot(self, x, y, r, c=255):
        self.draw.ellipse(((x-r)*S, (y-r)*S, (x+r)*S-1, (y+r)*S-1), c)

    def stroke(self, points, width, c=255):
        self.draw.line([(x*S, y*S) for x, y in points], c, round(S*width), "curve")
        # Закрываем просветы на стыках коротких отрезков кривой.
        for x, y in points:
            self.dot(x, y, width/2, c)

    def curve(self, points, width=13, c=255):
        # Цепочка кубических кривых Безье с круглыми концами.
        path = []
        for j in range(0, len(points)-1, 3):
            for i in range(41):
                t = i/40
                weights = ((1-t)**3, 3*t*(1-t)**2, 3*t*t*(1-t), t**3)
                path.append(tuple(sum(a*b for a, b in zip(axis, weights))
                                  for axis in zip(*points[j:j+4])))
        self.stroke(path, width, c)

    def mask(self, w, h):
        return self.im.resize((w, h), Image.Resampling.BOX)


def digit(n):
    a = Canvas(60, 96)
    if n == 0:
        a.box(1, 1, 58, 94, 29)
        a.box(14, 14, 32, 68, 16, 0)
    elif n == 1:
        a.stroke([(13, 24), (35, 8), (35, 88)], 14)
    elif n == 2:
        a.curve([(8, 24), (15, -3), (54, 4), (51, 30),
                 (50, 45), (24, 66), (8, 87)])
        a.stroke([(8, 87), (52, 87)], 13)
    elif n == 3:
        a.curve([(9, 18), (18, 1), (52, 4), (50, 27),
                 (49, 39), (38, 46), (26, 46),
                 (42, 46), (52, 54), (52, 68),
                 (52, 90), (20, 96), (8, 76)])
    elif n == 4:
        a.stroke([(43, 88), (43, 8), (7, 62), (53, 62)], 12.5)
        a.dot(43, 8, 6.25)
        a.dot(7, 62, 6.25)
    elif n == 5:
        a.stroke([(49, 8), (13, 8), (10, 44)], 13)
        a.curve([(10, 44), (25, 33), (52, 36), (52, 63),
                 (52, 90), (23, 96), (8, 79)])
    elif n in (6, 9):
        a.dot(30, 65, 29)
        a.dot(30, 65, 16, 0)
        a.curve([(8, 64), (8, 42), (23, 23), (39, 8)])
        if n == 9:
            a.im = a.im.transpose(Image.Transpose.ROTATE_180)
    elif n == 7:
        a.stroke([(8, 8), (52, 8), (18, 88)], 13)
        a.dot(52, 8, 6.5)
    elif n == 8:
        for y, r in [(27, 26), (66, 29)]:
            a.dot(30, y, r)
            a.dot(30, y, r-13, 0)
    return a


def icon(n):
    # Две независимые маски: цветной силуэт и контрастные детали.
    a, b = Canvas(44, 44), Canvas(44, 44)
    if n == 0:
        a.dot(22, 22, 19)
        a.dot(22, 22, 15, 0)
        b.stroke([(14, 17), (22, 22), (31, 12)], 3.5)
        a.dot(22, 22, 3)
    elif n == 1:
        b.dot(22, 26, 16)
        b.dot(22, 26, 13, 0)
        b.stroke([(17, 4), (27, 4)], 4)
        b.stroke([(22, 4), (22, 10)], 3)
        b.stroke([(33, 14), (36, 11)], 4)
        a.draw.pieslice((11*S, 15*S, 33*S, 37*S), -90, 43, 255)
        a.dot(22, 26, 2.5)
    elif n == 2:
        a.box(6, 20, 32, 20, 4)
        a.box(3, 13, 38, 8, 3)
        b.stroke([(22, 15), (22, 40)], 4)
        b.curve([(22, 14), (0, 13), (15, -9), (22, 14),
                 (29, -9), (44, 13), (22, 14)], 3)
    elif n == 3:
        a.dot(22, 22, 14)
        ring = [(22+21*cos(t)*.93+2*sin(t), 22-8*cos(t)+5*sin(t)) for t in
                [i*pi/90 for i in range(181)]]
        b.stroke(ring, 2.7)
        b.dot(22, 22, 14, 0)
        b.stroke(ring[:91], 2.7)
        b.dot(7, 8, 2)
        b.dot(36, 36, 1.6)
    elif n == 4:
        for x, y in [(10, 8), (34, 36)]:
            d = 1 if x == 10 else -1
            b.stroke([(x, y), (x+16*d, y)], 3)
            b.stroke([(x+12*d, y-4*d), (x+16*d, y), (x+12*d, y+4*d)], 3)
        a.dot(13, 26, 10)
        a.dot(13, 26, 6, 0)
        a.dot(31, 18, 10)
        a.dot(31, 18, 6, 0)
    elif n == 5:
        for x, y, h, layer in [(9, 24, 11, a), (22, 15, 14, b), (35, 8, 12, a)]:
            layer.stroke([(x, y-5), (x, y+h+5)], 2.6)
            layer.box(x-4, y, 8, h, 2)
    elif n == 6:
        a.curve([(22, 4), (16, 8), (10, 9), (6, 10),
                 (6, 27), (10, 34), (22, 40),
                 (34, 34), (38, 27), (38, 10),
                 (34, 9), (28, 8), (22, 4)], 3.5)
        for x, y in [(16, 21), (22, 15), (28, 18)]:
            b.stroke([(x, y), (x, 27)], 3)
    elif n == 7:
        b.box(6, 2, 32, 40, 6)
        b.box(9, 5, 26, 34, 3, 0)
        a.box(12, 8, 20, 7, 2)
        for x in [14, 22, 30]:
            for y in [20, 27, 34]:
                (a if x == 30 else b).dot(x, y, 2.2)
    else:
        for i in range(8):
            t = i*pi/4
            b.stroke([(22, 22), (22+16*cos(t), 22+16*sin(t))], 7)
        b.dot(22, 22, 15.5)
        b.dot(22, 22, 10, 0)
        a.dot(22, 22, 6.5)
    return a.mask(44, 44), b.mask(44, 44)


def detail(n):
    """Миниатюры 36×36: личный состав, техника, календарь, скрытые данные и баланс."""
    a, b = Canvas(36, 36), Canvas(36, 36)
    if n == 0:
        for x in (7, 29):
            b.dot(x, 13, 4)
            b.box(x-6, 19, 12, 10, 5)
        b.box(6, 15, 24, 18, 9, 0)
        a.dot(18, 10, 6)
        a.box(8, 18, 20, 14, 7)
    elif n == 1:
        a.box(2, 20, 32, 12, 6)
        a.box(5, 23, 26, 6, 3, 0)
        for x in (10, 18, 26):
            b.dot(x, 26, 2)
        b.box(6, 10, 16, 8, 3)
        b.stroke([(19, 13), (33, 7)], 3)
        b.stroke([(11, 10), (11, 6)], 3)
    elif n == 2:
        b.stroke([(4, 20), (4, 15), (22, 15), (31, 20), (4, 20)], 4)
        b.box(10, 7, 12, 7, 2)
        b.stroke([(19, 9), (29, 9)], 2.5)
        for x in (7, 18, 29):
            a.dot(x, 27, 4.4)
            a.dot(x, 27, 1.6, 0)
    elif n == 3:
        b.stroke([(3, 29), (14, 23), (30, 7)], 4)
        b.stroke([(28, 5), (32, 9)], 4)
        b.stroke([(17, 15), (22, 10)], 3)
        a.dot(17, 25, 8)
        a.dot(17, 25, 4.5, 0)
        b.dot(17, 25, 2)
    elif n == 4:
        for x in (7, 29):
            for y in (7, 29):
                b.stroke([(18, 18), (x, y)], 2.5)
                a.dot(x, y, 5.5)
                a.dot(x, y, 2.8, 0)
        b.box(13, 11, 10, 14, 4)
    elif n == 5:
        b.box(4, 6, 28, 27, 5)
        b.box(7, 13, 22, 17, 2, 0)
        for x in (11, 25):
            a.stroke([(x, 3), (x, 9)], 3)
        a.stroke([(12, 17), (24, 17), (12, 26), (24, 26), (12, 17)], 2)
    elif n == 7:  # кошелёк
        a.stroke([(5, 12), (6, 9), (24, 4), (26, 10)], 3)
        b.box(3, 10, 29, 22, 5)
        b.box(6, 13, 23, 16, 3, 0)
        a.box(19, 16, 15, 10, 4)
        a.dot(24, 21, 1.6, 0)
    elif n == 8:  # оплаченные дни
        b.box(3, 6, 30, 27, 5)
        b.box(6, 13, 24, 17, 2, 0)
        for x in (11, 25):
            a.stroke([(x, 3), (x, 9)], 3)
        a.stroke([(12, 21), (16, 25), (24, 17)], 3)
    else:
        b.curve([(2, 18), (10, 4), (26, 4), (34, 18),
                 (26, 32), (10, 32), (2, 18)], 2.5)
        b.dot(18, 18, 5.5)
        b.stroke([(5, 5), (31, 31)], 7, 0)
        a.stroke([(5, 5), (31, 31)], 3)
    return a.mask(36, 36), b.mask(36, 36)


def weather(n):
    # WeatherIcon, затем ветер, влажность, давление и осадки.
    a, b = Canvas(36, 36), Canvas(36, 36)
    if n == 1:
        a.dot(18, 18, 9)
        for i in range(8):
            u, v = cos(i*pi/4), sin(i*pi/4)
            b.stroke([(18+u*r, 18+v*r) for r in (13, 16)], 2.8)
    elif n == 2:
        a.dot(17, 19, 14)
        a.dot(23, 13, 13, 0)
        for x, y, r in [(23, 10, 4), (30, 18, 2)]:
            b.stroke([(x-r, y), (x+r, y)], 2)
            b.stroke([(x, y-r), (x, y+r)], 2)
    elif n == 8:
        for y, x, s in [(11, 18, -1), (18, 27, -1), (25, 21, 1)]:
            c = a if y == 18 else b
            c.stroke([(3 if y == 18 else 7, y), (x, y)], 2.7)
            c.curve([(x, y), (x+7, y), (x+5, y+s*10), (x, y+s*7)], 2.7)
    elif n == 9:
        b.curve([(18, 3), (14, 9), (7, 15), (7, 21),
                 (7, 36), (29, 36), (29, 21), (29, 15), (22, 9), (18, 3)], 2.6)
        a.curve([(12, 21), (12, 24), (14, 26), (17, 26)], 2.6)
    elif n == 10:
        b.dot(18, 18, 15)
        b.dot(18, 18, 12, 0)
        for x, y in [(10, 17), (13, 11), (19, 9)]:
            b.dot(x, y, 1.4)
        a.stroke([(18, 20), (26, 12)], 3)
        a.dot(18, 20, 3.5)
    else:
        y = 22 if n in (0, 3) else 17
        if n == 3:
            a.dot(24, 11, 8)
        b.dot(9, y-1, 7)
        b.dot(17, y-6, 9)
        b.dot(26, y-2, 8)
        b.box(9, y-3, 17, 9, 0)
        if n == 0:
            a.stroke([(12, 20), (24, 20)], 3)
        if n == 4:
            for x, j in [(5, 27), (10, 32)]:
                a.stroke([(x, j), (x+21, j)], 2.4)
        if n == 5:
            for x in (11, 19, 27):
                a.stroke([(x, 27), (x-3, 33)], 2.7)
        if n == 6:
            for x in (8, 18, 28):
                for i in range(3):
                    a.stroke([(x+r*cos(i*pi/3), 29+r*sin(i*pi/3)) for r in (-3.5, 3.5)], 1.7)
        if n == 7:
            p = [(20, 17), (14, 26), (22, 26), (16, 34)]
            b.stroke(p, 7, 0)
            a.stroke(p, 3.5)
    return a.mask(36, 36), b.mask(36, 36)


def compress(values):
    # Старшие 4 бита — длина серии минус 1, младшие — индекс в палитре.
    for v, run in groupby(values):
        count = len(list(run))
        while count:
            size = min(count, 16)
            yield (size-1)*16 + v
            count -= size


def main():
    out = ["// Сгенерировано tools/make_art.py", "#pragma once", "#include <Arduino.h>"]
    for name, count, w, h in [("face", 10, 60, 96), ("small", 10, 30, 48),
                              ("icons", 9, 44, 44), ("detail", 9, 36, 36), ("sky", 11, 36, 36)]:
        data, offsets = [], []
        for n in range(count):
            if name in ("icons", "detail", "sky"):
                a, b = {"icons": icon, "detail": detail, "sky": weather}[name](n)
                pixels = [round(x/255*7) if y < 128 and x > y else 8+round(y/255*7)
                          for x, y in zip(a.tobytes(), b.tobytes())]
            else:
                pixels = [round(x/17) for x in digit(n).mask(w, h).tobytes()]
            offsets.append(len(data))
            code = list(compress(pixels))
            assert pixels == [v & 15 for v in code for _ in range((v >> 4)+1)]
            data.extend(code)
        assert len(data) < 65536
        out.append(f"const uint16_t {name}Offset[] PROGMEM = {{{', '.join(map(str, offsets))}}};")
        out.append(f"const uint8_t {name}Data[] PROGMEM = {{")
        for k in range(0, len(data), 24):
            out.append("    " + ", ".join(map(str, data[k:k+24])) + ",")
        out.append("};")
        print(name, len(data), "bytes")
    (ROOT/"include"/"ui_art.h").write_text("\n".join(out)+"\n", encoding="utf-8")


if __name__ == "__main__":
    main()
