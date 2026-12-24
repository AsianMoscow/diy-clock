"""Текстуры атласа и фон орбит. Запуск: python3 firmware/tools/make_planets.py (numpy, Pillow)."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
RNG = np.random.default_rng(43)
ORBITS = [56, 76, 97, 118, 144, 172, 198, 222]
BASE = [(180, 171, 165), (255, 183, 79), (33, 134, 243), (239, 97, 49),
        (250, 201, 157), (249, 216, 155), (114, 232, 236), (61, 110, 253)]


def noise(h, w, scale):
    a = RNG.standard_normal((h // scale + 1, w // scale + 1)).astype('f')
    return np.asarray(Image.fromarray(a).resize((w, h), Image.Resampling.BICUBIC))


def mix(a, b, t):
    return a + (np.array(b) - a) * np.clip(t, 0, 1)[..., None]


def planet(i):
    h, w = 144, 192
    y, x = np.mgrid[:h, :w]
    r = 43 if i == 5 else 67
    x, y = (x - 95.5) / r, (y - 71.5) / r
    rho = np.hypot(x, y)
    z = np.sqrt(np.maximum(0, 1 - rho**2))
    # Многомасштабный рельеф и полосы облаков на наклонной сфере.
    n = sum(noise(h, w, s) * s**.42 for s in (1, 2, 4, 8, 16, 32)) / 5
    fine = noise(h, w, 2)
    lat = y + .17*x - .17*z
    bands = lat + .015*n + .006*fine
    color = np.broadcast_to(BASE[i], (h, w, 3)).astype(float).copy()
    if i == 0:
        color += (n*30 + fine*19)[..., None]
        for cx, cy, radius in RNG.uniform([-.8, -.8, .025], [.8, .8, .16], (45, 3)):
            d = np.hypot(x-cx, y-cy)/radius
            color += (np.exp(-70*(d-1)**2)*50 - 45*(d < .9))[..., None]
    elif i == 1:
        color += (28*np.sin(23*(bands+.32*x+.1*n))+n*19)[..., None]
    elif i == 2:
        land = (n > .43) & (rho < .94)
        color[land] = mix((44, 153, 111), (231, 207, 123), n[land]-.8)
        clouds = noise(h, w, 9) + .55*fine + .5*np.sin(30*bands)
        color = mix(color, (246, 254, 255), np.maximum(clouds-.7, (abs(lat)-.86)*10))
    elif i == 3:
        color += (n*31 + fine*9)[..., None]
        color[abs(lat)+.025*n > .94] = (244, 211, 181)
    elif i == 4:
        t = np.sin(20*bands) + .45*np.cos(70*bands) + .28*np.sin(130*bands)
        color = mix((168, 77, 52), (255, 244, 211), .64+.39*t)
        storm = np.hypot((x+.22)/.23, (lat-.24)/.102)
        color = mix(color, (222, 84, 37), 6*(1-storm)+.22*n)
    elif i == 5:
        color += (12*np.sin(20*bands)+8*np.sin(87*bands))[..., None]
    else:
        color += (11*np.cos(18*bands)+6*np.sin(42*bands))[..., None]
        if i == 7:
            color[np.hypot((x+.34)/.19, (lat-.13)/.082) < 1] *= .55
            color += (100*np.exp(-2000*(bands+.27)**2))[..., None]
    light = np.maximum(0, .7*z-.56*x-.42*y)
    color *= (.15 + .97*np.sqrt(light))[..., None]
    color += np.array([53, 89, 128]) * ((1-z)**3)[..., None]
    color[rho > 1] = 0
    if i == 5:
        v = y + .32*x
        ring = np.hypot(x, v/.27)
        mask = (ring > 1.24) & (ring < 2.19) & ((v > 0) | (rho > 1))
        value = .83+.11*np.sin(114*ring)+.07*np.cos(42*ring)-.53*(abs(ring-1.88)<.05)
        color[mask] = value[mask, None] * np.array([245, 220, 179])
    return Image.fromarray(np.uint8(np.clip(color, 0, 255)))


def sky():
    h, w = 180, 480
    y, x = np.mgrid[:h, :w]
    cloud = sum(noise(h, w, s)*s**.4 for s in (2, 4, 8, 16, 32, 64))/7
    strength = np.exp(-((y+.34*x-170+cloud*17)/48)**2)*np.clip(.6+.35*cloud, 0, 1)
    a = mix((6, 12, 28), mix((27, 66, 104), (70, 38, 105), x/w), strength)
    a += np.exp(-np.hypot(x-240, y-90)/21)[..., None]*[209, 77, 10]
    img = Image.fromarray(np.uint8(a)).resize((w*3, h*3))
    draw = ImageDraw.Draw(img)
    for i, rx in enumerate(ORBITS):
        ry = round(rx*.35)
        draw.ellipse(((240-rx)*3, (90-ry)*3, (240+rx)*3, (90+ry)*3),
                     outline='#43c4d6' if i == 2 else '#52678c', width=3)
    img = img.resize((w, h), Image.Resampling.LANCZOS)
    draw = ImageDraw.Draw(img)
    for i in range(390):
        x, y = RNG.integers((3, 3), (477, 177))
        if i < 13:
            draw.line((x-2, y, x+2, y), fill='#688aba')
            draw.line((x, y-2, x, y+2), fill='#688aba')
        draw.point((x, y), fill='#eaffff' if i < 95 else '#627eaa')
    return img


def indexed(img, transparent):
    # Индекс 0 у портретов прозрачный. Два пикселя на байт.
    a = np.asarray(img)
    if transparent:
        pixels = a[np.any(a, axis=2)]
        pal = Image.fromarray(pixels[None]).quantize(15)
        colors = np.array(pal.getpalette(), dtype='B').reshape(-1, 3)
        colors = np.vstack([[0, 0, 0], colors])
    else:
        colors = np.array([list(bytes.fromhex(c)) for c in (
            '060c1c','0b1429','101d39','16284a','1c3960','211c3e','322454','452b66',
            '40537a','566b92','8aaad7','eaffff','35acbe','50233d','8b382b','cc6818')])
    ref = Image.new('P', (1, 1))
    ref.putpalette(bytes(np.uint8(colors)))
    idx = np.array(img.quantize(palette=ref, dither=Image.Dither.NONE))
    assert idx.max() < 16
    return colors.astype(int), idx


def generate():
    images = [indexed(sky(), False)] + [indexed(planet(i), True) for i in range(8)]
    with (ROOT/'include/features/planet_art.h').open('w') as f:
        print('// Создано tools/make_planets.py. RGB565, 4 бита на пиксель.\n#pragma once', file=f)
        print('static const uint16_t palettes[][16] PROGMEM = {', file=f)
        for colors, _ in images:
            vals = [(r >> 3)*2048 + (g >> 2)*32 + (b >> 3) for r,g,b in colors]
            print('    {' + ','.join(map(str, vals)) + '},', file=f)
        print('};\nstatic const uint8_t atlas[] PROGMEM = {', file=f)
        for _, idx in images:
            packed = (idx[:, ::2]*16 + idx[:, 1::2]).reshape(-1, 48)
            for row in packed:
                print(','.join(map(str, row)) + ',', file=f)
        print('};', file=f)
    return images


if __name__ == '__main__':
    generate()
