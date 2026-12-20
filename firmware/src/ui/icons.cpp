#include "app/app.h"

const char* weatherText(WeatherIcon ic) {
    switch (ic) {
        case W_SUN:
        case W_MOON:  return "ясно";
        case W_FOG:   return "туман";
        case W_CLOUD: return "облачно";
        case W_RAIN:  return "дождь";
        case W_SNOW:  return "снег";
        case W_STORM: return "гроза";
        default:      return "нет данных";
    }
}

void drawMask(int x, int y, int w, int h, const uint8_t* src, const uint16_t* palette) {
    uint16_t line[60];
    int left = 0;
    uint16_t color = 0;
    tft.startWrite();
    tft.setAddrWindow(x, y, w, h);
    for (int row = 0; row < h; row++) {
        for (int i = 0; i < w; i++) {
            if (!left) {
                uint8_t run = pgm_read_byte(src);
                ++src;
                left = 1 + (run >> 4);
                color = palette[run & 15];
            }
            line[i] = color;
            left--;
        }
        tft.pushColors(line, w);
    }
    tft.endWrite();
}

void drawWeatherIcon(int cx, int cy, uint8_t ic, bool dim, uint16_t bg) {
    if (ic > SKY_PRESS) ic = W_UNKNOWN;
    bool warm = ic == W_SUN || ic == W_MOON || ic == W_CLOUD || ic == W_STORM;
    uint16_t accent = dim ? C_DIM : warm ? C_WARN : C_ACCENT;
    uint16_t body = dim ? C_DIM : ic >= W_CLOUD && ic <= W_STORM ? C_CLOUD : C_TEXT;
    uint16_t palette[16];
    for (int i = 0; i < 8; ++i) {
        palette[i] = lerp565(bg, accent, i * 256 / 7);
        palette[i + 8] = lerp565(bg, body, i * 256 / 7);
    }
    drawMask(cx - 18, cy - 18, 36, 36, skyData + pgm_read_word(skyOffset + ic), palette);
}

void drawDigit(int x, int y, int d, bool big, uint16_t fg) {
    uint16_t palette[16];
    for (int i = 0; i < 16; i++) palette[i] = lerp565(C_BG, fg, i * 256 / 15);
    if (big) drawMask(x, y, 60, 96, faceData + pgm_read_word(faceOffset + d), palette);
    else drawMask(x, y, 30, 48, smallData + pgm_read_word(smallOffset + d), palette);
}

void drawSunEvent(int x, int y, bool up, uint16_t c, uint16_t bg) {
    const int cx = x + 12, hy = y + 16;
    tft.fillRect(x, y, 24, 22, bg);
    tft.fillCircle(cx, hy, 6, c);
    tft.fillRect(x, hy + 1, 24, 6, bg);                       // нижняя половина — «за горизонтом»
    tft.drawFastHLine(x, hy + 2, 24, c);                      // горизонт
    tft.drawLine(cx - 10, hy - 1, cx - 8, hy - 1, c);         // лучи
    tft.drawLine(cx + 8, hy - 1, cx + 10, hy - 1, c);
    tft.drawLine(cx - 8, hy - 7, cx - 6, hy - 5, c);
    tft.drawLine(cx + 8, hy - 7, cx + 6, hy - 5, c);
    if (up) tft.fillTriangle(cx, y, cx - 4, y + 5, cx + 4, y + 5, c);
    else tft.fillTriangle(cx - 4, y, cx + 4, y, cx, y + 5, c);
}

void drawQuoteIcon(int x, int y, uint16_t c, uint16_t bg) {
    for (int k = 0; k < 2; k++) {
        int cx = x + 8 + k * 15, cy = y + 16;
        tft.fillSmoothCircle(cx, cy, 6, c, bg);
        tft.fillTriangle(cx - 6, cy - 1, cx - 1, cy - 5, cx + 3, y + 2, c);
    }
}

void drawGear(int cx, int cy, int r, uint16_t c, uint16_t bg) {
    for (int k = 0; k < 8; k++) {
        float a = k * PI / 4;
        tft.drawWideLine(cx + r * 0.55f * cosf(a), cy + r * 0.55f * sinf(a),
                         cx + r * cosf(a), cy + r * sinf(a), r * 0.42f, c, bg);
    }
    tft.fillSmoothCircle(cx, cy, r * 3 / 4, c, bg);
    tft.fillSmoothCircle(cx, cy, r * 3 / 10, bg, c);
}

void drawMenuItemIcon(uint8_t icon, int cx, int cy, uint16_t bg) {
    const uint16_t accents[] = {C_ACCENT, C_WARN, C_BAD, theme.light ? HEX565(0x7545B8) : HEX565(0xBAA3FF),
                                C_GOOD, C_ACCENT, C_BAD, C_WARN, C_ACCENT};
    uint16_t palette[16];
    for (int i = 0; i < 8; i++) {
        palette[i] = lerp565(bg, accents[icon], i * 256 / 7);
        palette[8 + i] = lerp565(bg, C_TEXT, i * 256 / 7);
    }
    drawMask(cx - 22, cy - 22, 44, 44, iconsData + pgm_read_word(iconsOffset + icon), palette);
}

void drawDetail(DetailIcon icon, int cx, int cy, uint16_t accent, uint16_t bg) {
    uint16_t palette[16];
    for (int i = 0; i < 8; ++i) {
        palette[i] = lerp565(bg, accent, i * 256 / 7);
        palette[i + 8] = lerp565(bg, C_TEXT, i * 256 / 7);
    }
    drawMask(cx - 18, cy - 18, 36, 36, detailData + pgm_read_word(detailOffset + icon), palette);
}

void drawGlobe(int cx, int cy, int r, uint16_t c, uint16_t bg) {
    tft.fillCircle(cx, cy, r + 1, bg);
    tft.drawSmoothCircle(cx, cy, r, c, bg);
    tft.drawEllipse(cx, cy, r / 2, r, c);
    tft.drawFastVLine(cx, cy - r, 2 * r + 1, c);
    tft.drawFastHLine(cx - r, cy, 2 * r + 1, c);
    int dy = r / 2, hw = r * 7 / 8;
    tft.drawFastHLine(cx - hw, cy - dy, 2 * hw + 1, c);
    tft.drawFastHLine(cx - hw, cy + dy, 2 * hw + 1, c);
}

uint16_t netColor(NetLevel lv) {
    switch (lv) {
        case NL_OK:      return C_GOOD;
        case NL_PARTIAL: return C_WARN;
        case NL_DOWN:    return C_BAD;
        default:         return C_DIM;
    }
}

