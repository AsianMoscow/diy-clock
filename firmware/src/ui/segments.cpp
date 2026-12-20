#include "app/app.h"

uint16_t lerp565(uint16_t a, uint16_t b, int k) {
    int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
    int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + (br - ar) * k / 256;
    int g = ag + (bg - ag) * k / 256;
    int bl = ab + (bb - ab) * k / 256;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void segH(int x0, int x1, int cy, int hw, uint16_t c) {
    tft.fillRect(x0 + hw, cy - hw, x1 - x0 - 2 * hw + 1, 2 * hw + 1, c);
    tft.fillTriangle(x0, cy, x0 + hw, cy - hw, x0 + hw, cy + hw, c);
    tft.fillTriangle(x1, cy, x1 - hw, cy - hw, x1 - hw, cy + hw, c);
}

void segV(int cx, int y0, int y1, int hw, uint16_t c) {
    tft.fillRect(cx - hw, y0 + hw, 2 * hw + 1, y1 - y0 - 2 * hw + 1, c);
    tft.fillTriangle(cx, y0, cx - hw, y0 + hw, cx + hw, y0 + hw, c);
    tft.fillTriangle(cx, y1, cx - hw, y1 - hw, cx + hw, y1 - hw, c);
}

void drawSeg(const SegDigit& d, int s, uint16_t c) {
    const int hw = d.t / 2;
    const int g = d.t >= 9 ? 2 : 1;                  // зазор между сегментами
    const int L = d.x + hw, R = d.x + d.w - 1 - hw;  // оси вертикальных сегментов
    const int T = d.y + hw, B = d.y + d.h - 1 - hw;  // оси горизонтальных
    const int Mid = d.y + (d.h - 1) / 2;
    switch (s) {
        case 0: segH(L + g, R - g, T, hw, c); break;    // a
        case 1: segV(R, T + g, Mid - g, hw, c); break;  // b
        case 2: segV(R, Mid + g, B - g, hw, c); break;  // c
        case 3: segH(L + g, R - g, B, hw, c); break;    // d
        case 4: segV(L, Mid + g, B - g, hw, c); break;  // e
        case 5: segV(L, T + g, Mid - g, hw, c); break;  // f
        case 6: segH(L + g, R - g, Mid, hw, c); break;  // g
    }
}

void segDrawAll(SegDigit& d, uint8_t mask) {
    for (int s = 0; s < 7; s++) drawSeg(d, s, ((mask >> s) & 1) ? d.on : d.off);
    d.to = mask;
    d.settled = 0x7F;
    d.anim = false;
}

void segSet(SegDigit& d, uint8_t mask) {
    if (mask == d.to) return;
    if (d.anim) segDrawAll(d, d.to);  // предыдущая анимация не успела — доводим мгновенно
#if CLOCK_ANIM
    uint8_t changed = d.to ^ mask;
    d.to = mask;
    d.settled = (uint8_t)(~changed & 0x7F);
    d.start = millis();
    d.anim = true;
#else
    segDrawAll(d, mask);
#endif
}

void segUpdate(SegDigit& d) {
    if (!d.anim) return;
    long el = (long)(millis() - d.start);
    for (int k = 0; k < 7; k++) {
        int s = SNAKE[k];
        if ((d.settled >> s) & 1) continue;
        long t = el - (long)k * d.stagger;
        if (t < 0) continue;  // очередь этого сегмента ещё не пришла
        bool on = (d.to >> s) & 1;
        if (t >= d.dur) {
            drawSeg(d, s, on ? d.on : d.off);
            d.settled |= 1 << s;
            continue;
        }
        int p = (int)(t * 256 / d.dur);
        uint16_t c;
        if (on) c = (p < 100) ? lerp565(d.off, C_TEXT, p * 256 / 100)            // вспышка
                              : lerp565(C_TEXT, d.on, (p - 100) * 256 / 156);   // остывание
        else c = lerp565(d.on, d.off, p);
        drawSeg(d, s, c);
    }
    if (d.settled == 0x7F) d.anim = false;
}



const uint8_t SEG_MASK[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};


const uint8_t SNAKE[7] = {0, 1, 6, 4, 3, 2, 5};
