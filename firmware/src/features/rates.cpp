#include "app/app.h"

void drawRates(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    const CurrencyCard cards[] = {
        {"Доллар", "USD", "$", RGB(46, 160, 90), &M.usd},
        {"Евро", "EUR", "€", RGB(60, 120, 220), &M.eur},
        {"Юань", "CNY", "¥", RGB(225, 70, 70), &M.cny},
    };
    const int cw = 148, ch = 118, cy = 52, xs[3] = {12, 166, 320};
    const int xy = 178, xh = 82;   // карточка кросс-курсов

    if (full) {
        drawChrome();
        drawScreenHeader("Курсы ЦБ", "рублей за единицу");
        for (int i = 0; i < 3; i++) {
            int x = xs[i];
            panel(x, cy, cw, ch);
            tft.fillSmoothCircle(x + 26, cy + 26, 15, cards[i].color, C_CARD);
            useFont(F_M);
            txt(cards[i].sym, x + 26, cy + 26 - tft.fontHeight() / 2 + 1, F_M, 0xFFFF, cards[i].color, TC_DATUM, 0, false);
            txt(cards[i].name, x + 50, cy + 8, F_S, C_TEXT, C_CARD);
            txt(cards[i].code, x + 50, cy + 28, F_S, C_TEXT2, C_CARD);
        }
        panel(12, xy, W - 24, xh);
        tft.drawFastVLine(CX, xy + 12, xh - 24, C_LINE);
        txt("EUR / USD", 28, xy + 10, F_S, C_TEXT2, C_CARD);
        txt("USD / CNY", CX + 16, xy + 10, F_S, C_TEXT2, C_CARD);
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool stale = isStale(M.ratesS, STALE_RATES_SEC);
    for (int i = 0; i < 3; i++) {
        int x = xs[i];
        const Quote& q = *cards[i].q;
        char v[24] = "—", ch_[24] = "";
        if (q.has) fmtNum(v, sizeof(v), q.val, 2);
        txtOn(v, x + 14, cy + 50, cw - 28, 40, F_T, stale ? C_DIM : C_TEXT);
        useFont(F_T);
        int vw = tft.textWidth(v);
        if (q.has) txt("₽", x + 14 + vw + 5, cy + 50 + 11, F_S, C_TEXT2, C_CARD, TL_DATUM, 0, false);
        // изменение за день в рублях: ▲ 0,37 ₽
        char cp[24] = "";
        if (q.has) {
            fmtNum(ch_, sizeof(ch_), fabs(q.chg), 2);
            snprintf(cp, sizeof(cp), "%s ₽", ch_);
        }
        uint16_t fg, bg;
        pillColors(signOf(q.chg), stale, fg, bg);
        pill(x + 14, cy + 86, cp, fg, bg, cw - 28, signOf(q.chg), true);
    }

    const Quote* cross[2] = {&M.eurUsd, &M.usdCny};
    for (int i = 0; i < 2; i++) {
        int x = i == 0 ? 28 : CX + 16, xr = i == 0 ? CX - 14 : W - 26;
        char v[24] = "—";
        if (cross[i]->has) fmtNum(v, sizeof(v), cross[i]->val, 4);
        txtOn(v, x, xy + 36, 120, 34, F_M, stale ? C_DIM : C_TEXT);
        changePill(xr, xy + 40, *cross[i], stale, 84);
    }
    drawFooter(M.ratesS, STALE_RATES_SEC);
}

