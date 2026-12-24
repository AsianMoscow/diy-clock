#include "app/app.h"

void calButton(int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg, FontId f ) {
    label = tr(label);
    tft.fillRoundRect(x, y, w, h, min(12, h / 2), bg);
    if (!strcmp(label, "◀") || !strcmp(label, "▶")) {
        int cx = x + w / 2, cy = y + h / 2, dx = !strcmp(label, "◀") ? 4 : -4;
        for (int dy : {-7, 7}) tft.drawWideLine(cx + dx, cy + dy, cx - dx, cy, 3, fg, bg);
        return;
    }
    useFont(f);
    if (f == F_M && tft.textWidth(label) > w - 12) {   // длинная надпись ("Сентябрь 2026") — мельче
        f = F_S;
        useFont(f);
    }
    int th = tft.fontHeight();
    txt(label, x + w / 2, y + (h - th) / 2, f, fg, bg, TC_DATUM, 0, false);
}

void txtOn(const char* s, int x, int y, int w, int h, FontId f, uint16_t fg, uint16_t bg ,
           uint8_t datum ) {
    if (drawnAlready(x, y, hashMix(hashMix(hashStr(s), fg), (bg << 8) ^ f))) return;   // не изменилось
    int cx = datum == TR_DATUM ? x - w : x;
    tft.fillRect(cx, y, w, h, bg);
    txt(s, x, y, f, fg, bg, datum, 0, false);
}

void pill(int x, int y, const char* t, uint16_t fg, uint16_t bg, int clearW, int arrow , bool left ) {
    t = tr(t);
    if (drawnAlready(x, y, hashMix(hashMix(hashMix(hashStr(t), fg), bg), arrow + 2))) return;
    tft.fillRect(left ? x : x - clearW, y, clearW, 24, C_CARD);
    if (!*t) return;
    useFont(F_S);
    int tw = tft.textWidth(t);
    int w = tw + 16 + (arrow ? 12 : 0);
    int x0 = left ? x : x - w;
    tft.fillRoundRect(x0, y, w, 24, 12, bg);
    int tx = x0 + 8;
    if (arrow > 0) tft.fillTriangle(tx, y + 16, tx + 8, y + 16, tx + 4, y + 8, fg);
    if (arrow < 0) tft.fillTriangle(tx, y + 8, tx + 8, y + 8, tx + 4, y + 16, fg);
    if (arrow) tx += 12;
    txt(t, tx, y + 1, F_S, fg, bg, TL_DATUM, 0, false);
}

int signOf(float v) { return v > 0.005f ? 1 : (v < -0.005f ? -1 : 0); }

void pillColors(int sign, bool dim, uint16_t& fg, uint16_t& bg) {
    fg = dim ? C_DIM : (sign > 0 ? C_GOOD : (sign < 0 ? C_BAD : C_TEXT2));
    bg = (dim || !sign) ? C_LINE : lerp565(C_CARD, fg, 56);
}

void changePill(int xr, int y, const Quote& q, bool dim, int clearW ) {
    if (!q.has) return pill(xr, y, "", 0, 0, clearW);
    char num[16], t[24];
    fmtNum(num, sizeof(num), fabs(q.pct), 2);
    snprintf(t, sizeof(t), "%s%%", num);
    uint16_t fg, bg;
    pillColors(signOf(q.pct), dim, fg, bg);
    pill(xr, y, t, fg, bg, clearW, signOf(q.pct));
}

void drawScreenHeader(const char* title, const char* right) {
    drawTitle(title);
    if (right) txt(right, W - 16, 15, F_S, C_TEXT2, C_BG, TR_DATUM);
}

void drawConfirmDialog(const char* title, const char* l1, const char* l2) {
    tft.fillRoundRect(D_X - 3, D_Y - 3, D_W + 6, D_H + 6, 16, C_BG);      // тень-рамка
    panel(D_X, D_Y, D_W, D_H);
    tft.fillRoundRect(CX - 22, D_Y + 7, 44, 4, 2, C_BAD);
    txt(title, D_X + D_W / 2, D_Y + 18, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(l1, D_X + D_W / 2, D_Y + 58, F_S, C_TEXT2, C_CARD, TC_DATUM);
    txt(l2, D_X + D_W / 2, D_Y + 80, F_S, C_TEXT2, C_CARD, TC_DATUM);
    calButton(D_CANCEL_X, D_BTN_Y, D_BTN_W, D_BTN_H, "Отмена", C_BTN, C_TEXT, F_S);
    calButton(D_OK_X, D_BTN_Y, D_BTN_W, D_BTN_H, "Перезагрузить", C_BAD, C_BG, F_S);
}

bool dialogOkHit(int x, int y) {
    return y >= D_BTN_Y - 6 && y < D_BTN_Y + D_BTN_H + 6 && x >= D_OK_X - 4 && x < D_OK_X + D_BTN_W + 4;
}

