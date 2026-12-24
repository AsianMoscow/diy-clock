#include "app/app.h"

unsigned long eyeHoldT0 = 0;

bool lossUnlocked = false;

void incPill(int xr, int y, long inc, bool has, bool dim, int clearW) {
    char t[24] = "";
    if (has && inc) fmtNum(t, sizeof(t), inc, 0, true);
    pill(xr, y, t, dim ? C_DIM : C_WARN, dim ? C_LINE : lerp565(C_CARD, C_WARN, 48), clearW);
}

void drawDayBadge(bool has, long day, bool dim) {
    if (drawnAlready(W - 200, 8, hashMix(hashMix(has, day), dim))) return;
    tft.fillRect(W - 200, 8, 192, 38, C_BG);
    if (!has) return;
    char num[16];
    fmtNum(num, sizeof(num), day, 0);
    useFont(F_M);
    int nw = tft.textWidth(num);
    useFont(F_S);
    int lw = tft.textWidth(tr("день"));
    const int h = 34, y = 10, padX = 14, gap = 8;
    int w = padX + lw + gap + nw + padX;
    int x = W - 16 - w;
    uint16_t bg = lerp565(C_BG, dim ? C_DIM : C_ACCENT, 44);
    tft.fillRoundRect(x, y, w, h, h / 2, bg);
    tft.drawRoundRect(x, y, w, h, h / 2, lerp565(C_BG, dim ? C_DIM : C_ACCENT, 110));
    int ny = y + (h - font_m_height) / 2 + 1;
    txt("день", x + padX, ny + (font_m_ascent - font_s_ascent), F_S, C_TEXT2, bg, TL_DATUM, 0, false);
    txt(num, x + padX + lw + gap, ny, F_M, dim ? C_TEXT2 : C_ACCENT, bg, TL_DATUM, 0, false);
}

void drawEyeBadge() {
    tft.fillSmoothCircle(EYE_X, EYE_Y, EYE_R + 4, C_LINE, C_CARD);
    tft.fillSmoothCircle(EYE_X, EYE_Y, EYE_R, C_BTN, C_LINE);
    drawDetail(DI_HIDDEN, EYE_X, EYE_Y, C_ACCENT, C_BTN);
}

void drawLossesLocked() {
    drawChrome();
    drawScreenHeader("Потери", nullptr);
    panel(12, 52, W - 24, 224);
    drawEyeBadge();
    txt("Данные скрыты", CX, 186, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt("Удерживайте значок 3 секунды", CX, 225, F_S, C_TEXT2, C_CARD, TC_DATUM);
}

void drawEyeProgress(float p) {
    int end = (int)(360 * p);
    if (end <= 0) return;
    const int r = EYE_R + 4;
    int a0 = 180, a1 = 180 + end;                                           // от 12 часов по часовой
    if (a1 <= 360) tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, a0, a1, C_ACCENT, C_CARD, false);
    else {
        tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, a0, 360, C_ACCENT, C_CARD, false);
        tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, 0, a1 - 360, C_ACCENT, C_CARD, false);
    }
}

bool eyeHit(int x, int y) {
    return current == S_LOSSES && !lossUnlocked && abs(x - EYE_X) < EYE_R + 24 && abs(y - EYE_Y) < EYE_R + 24;
}

void eyeHoldStart() {
    eyeHoldT0 = millis();
}

bool eyeHoldTick() {
    float p = min(1.0f, (millis() - eyeHoldT0) / (float)EYE_HOLD_MS);
    static unsigned long lastRing = 0;
    if (millis() - lastRing > 60) {
        lastRing = millis();
        drawEyeProgress(p);
    }
    if (p < 1) return false;
    lossUnlocked = true;
    drawCurrent(true);
    return true;
}

void eyeHoldCancel() {                     // отпустили раньше — кольцо прогресса убрать
    if (current == S_LOSSES && !lossUnlocked && !menuOpen) drawEyeBadge();
}

void drawLosses(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    struct Tile { const char* name; const Loss* l; DetailIcon icon; };
    const Tile tiles[4] = {{"Танки", &M.tanks, DI_TANK}, {"ББМ", &M.apv, DI_APV},
                           {"Артсистемы", &M.artillery, DI_GUN}, {"БПЛА", &M.uav, DI_UAV}};
    const int hy = 52, hh = 76;
    const int ty[2] = {136, 210}, tx[2] = {12, 244}, tw = 224, th = 66;

    if (!lossUnlocked) {
        if (full) drawLossesLocked();
        return;
    }
    if (full) {
        drawChrome();
        panel(12, hy, W - 24, hh);
        drawScreenHeader("Потери", nullptr);
        drawDetail(DI_PEOPLE, 46, hy + 38, C_ACCENT, C_CARD);
        txt("Личный состав", 82, hy + 6, F_S, C_TEXT2, C_CARD);
        txt("7 дней →", 244, hy + 6, F_S, C_ACCENT, C_CARD);
        txt("За сутки", W - 30, hy + 6, F_S, C_TEXT2, C_CARD, TR_DATUM);
        for (int i = 0; i < 4; i++) {
            int x = tx[i % 2], y = ty[i / 2];
            panel(x, y, tw, th);
            drawDetail(tiles[i].icon, x + 25, y + 33, C_ACCENT, C_CARD);
            txt(tiles[i].name, x + 50, y + 5, F_S, C_TEXT2, C_CARD);
        }
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool stale = isStale(M.lossesS, STALE_LOSSES_SEC);
    drawDayBadge(M.lossesS.has, M.day, stale);
    bool has = M.lossesS.has;
    char v[24] = "—";
    if (has) fmtNum(v, sizeof(v), M.personnel.total, 0);
    txtOn(v, 82, hy + 29, 216, 38, F_T, stale ? C_DIM : C_TEXT);
    incPill(W - 30, hy + 36, M.personnel.inc, has, stale, 144);

    for (int i = 0; i < 4; i++) {
        int x = tx[i % 2], y = ty[i / 2];
        char tv[24] = "—";
        if (has) fmtNum(tv, sizeof(tv), tiles[i].l->total, 0);
        useFont(F_M);
        FontId f = tft.textWidth(tv) <= 90 ? F_M : F_S;
        txtOn(tv, x + 50, y + 28, 90, 33, f, stale ? C_DIM : C_TEXT);
        incPill(x + tw - 9, y + 32, tiles[i].l->inc, has, stale, 74);
    }
    drawFooter(M.lossesS, STALE_LOSSES_SEC);
}

