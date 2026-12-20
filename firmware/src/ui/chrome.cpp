#include "app/app.h"

void drawBottomBar() {
    if (current == S_GRAPH) return;                  // графики возвращаются на главный по любому касанию
    drawMenuButton();
}

void drawChrome() {
    drawCacheReset();             // экран стирается целиком — всё нарисуем заново
    tft.fillScreen(C_BG);
    drawBottomBar();
}

void panel(int x, int y, int w, int h) {
    tft.fillSmoothRoundRect(x, y, w, h, 16, C_CARD, C_BG);
    if (C_BG == C_CARD) tft.drawRoundRect(x, y, w, h, 16, C_LINE);
}

void drawTitle(const char* s) {
    tft.fillRoundRect(14, 14, 5, 23, 2, C_ACCENT);
    txt(s, 30, 6, F_T, C_TEXT);
}

void drawFooter(const Section& s, long limit) {
    char buf[96];
    bool stale = isStale(s, limit);
    if (stale) {
        staleLine(buf, sizeof(buf), s, limit);
    } else {
        char ag[32];
        fmtAge(ageNow(s), ag, sizeof(ag));
        snprintf(buf, sizeof(buf), "обновлено %s", ag);
    }
    txt(buf, CX, FOOTER_Y, F_S, stale ? C_WARN : C_TEXT2, C_BG, TC_DATUM, 364);
}

bool needsUpdate(bool full, uint32_t& ver, unsigned long& last) {
    if (full || ver != dataVersion || millis() - last > AGE_REDRAW_MS) {
        ver = dataVersion;
        last = millis();
        return true;
    }
    return false;
}

