#include "app/app.h"

int drawCacheN = 0;

DrawCacheEntry drawCache[DRAW_CACHE_N];

FontId curFont = F_NONE;

void useFont(FontId f) {
    if (f == curFont) return;
    if (curFont != F_NONE) tft.unloadFont();
    switch (f) {
        case F_S:    tft.loadFont(font_s); break;
        case F_M:    tft.loadFont(font_m); break;
        case F_T:    tft.loadFont(font_t); break;
        default: break;
    }
    curFont = f;
}

void txt(const char* s, int x, int y, FontId f, uint16_t fg, uint16_t bg ,
         uint8_t datum , int pad , bool fill ) {
    s = tr(s);
    useFont(f);
    tft.setTextDatum(datum);
    tft.setTextColor(fg, bg, fill);
    int w = tft.textWidth(s);
    if (*s) tft.drawString(s, x, y);
    if (pad > w) {
        int h = tft.fontHeight();
        int extra = pad - w;
        switch (datum) {
            case TL_DATUM: tft.fillRect(x + w, y, extra, h, bg); break;
            case TR_DATUM: tft.fillRect(x - pad, y, extra, h, bg); break;
            case TC_DATUM:
                tft.fillRect(x - pad / 2, y, extra / 2 + 1, h, bg);
                tft.fillRect(x + w / 2, y, extra / 2 + 1, h, bg);
                break;
            default: break;
        }
    }
}

uint32_t hashStr(const char* s, uint32_t h ) {
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

uint32_t hashMix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

void drawCacheReset() { drawCacheN = 0; }

bool drawnAlready(int x, int y, uint32_t h) {
    for (int i = 0; i < drawCacheN; i++) {
        if (drawCache[i].x == x && drawCache[i].y == y) {
            if (drawCache[i].h == h) return true;
            drawCache[i].h = h;
            return false;
        }
    }
    if (drawCacheN < DRAW_CACHE_N) drawCache[drawCacheN++] = {(int16_t)x, (int16_t)y, h};
    return false;
}

void txtRow(const char* t, int x, int y, int w, int rowY, int rowH, FontId f, uint16_t fg, uint16_t bg) {
    useFont(f);
    const int fh = tft.fontHeight();
    if (y > rowY) tft.fillRect(x, rowY, w, y - rowY, bg);
    if (*t) txt(t, x, y, f, fg, bg, TL_DATUM, w);
    else tft.fillRect(x, y, w, min(fh, rowY + rowH - y), bg);
    if (y + fh < rowY + rowH) tft.fillRect(x, y + fh, w, rowY + rowH - y - fh, bg);
}

