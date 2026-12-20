#include "app/app.h"

void drawChartCard(int cx, int cy, int cw, int ch, const ChartStyle& st, const int16_t* v, const char* liveVal) {
    panel(cx, cy, cw, ch);
    txt(st.title, cx + 14, cy + 8, F_S, C_TEXT, C_CARD);
    useFont(F_S);
    txt(st.sub, cx + 14 + tft.textWidth(st.title) + 8, cy + 8, F_S, C_TEXT2, C_CARD);

    const int x0 = cx + 14, x1 = cx + cw - 50, y0 = cy + 46, y1 = cy + ch - 26;

    // Пределы шкалы
    int lo = INT16_MAX, hi = INT16_MIN, last = NO_VAL, n = 0;
    for (int i = 0; i < HIST_POINTS; i++) {
        if (v[i] == NO_VAL) continue;
        lo = min(lo, (int)v[i]);
        hi = max(hi, (int)v[i]);
        last = v[i];
        n++;
    }

    // Текущее значение — крупно справа вверху
    char cur[24] = "—", num[16];
    if (liveVal) strlcpy(cur, liveVal, sizeof(cur));
    else if (last != NO_VAL) {
        fmtNum(num, sizeof(num), last / 10.0, st.minSpan >= 40 ? 0 : 1);
        snprintf(cur, sizeof(cur), "%s%s", num, st.unit);
    }
    txt(cur, cx + cw - 14, cy + 4, F_M, st.color, C_CARD, TR_DATUM, 0, false);
    useFont(F_M);
    const int curW = tft.textWidth(cur);

    if (n < 2) {
        txt(hist24.err[0] ? hist24.err : "данные копятся — график появится через пару минут",
            (x0 + x1) / 2, (y0 + y1) / 2 - 10, F_S, C_DIM, C_CARD, TC_DATUM, 0, false);
        return;
    }

    int span = max(hi - lo, st.minSpan);
    int mid = (hi + lo) / 2;
    lo = mid - span / 2 - span / 8;
    hi = mid + span / 2 + span / 8;
    lo = (int)floorf(lo / (float)st.roundTo) * st.roundTo;
    hi = (int)ceilf(hi / (float)st.roundTo) * st.roundTo;
    auto Y = [&](int val) { return y1 - (int)((long)(val - lo) * (y1 - y0) / max(1, hi - lo)); };

    // Сетка: три горизонтали пунктиром и подписи шкалы справа
    for (int k = 0; k <= 2; k++) {
        int gy = y0 + (y1 - y0) * k / 2;
        for (int x = x0; x < x1; x += 6) tft.drawFastHLine(x, gy, 3, C_LINE);
        int gv = hi - (hi - lo) * k / 2;
        fmtNum(num, sizeof(num), gv / 10.0, st.roundTo >= 10 ? 0 : 1);
        txt(num, cx + cw - 10, gy - 11, F_S, C_TEXT2, C_CARD, TR_DATUM, 0, false);
    }

    // Вертикали каждые 6 часов и подписи времени
    const long spanSec = (long)hist24.step * HIST_POINTS;
    const long start = (long)hist24.end - spanSec;
    for (long t = (start / 3600 + 1) * 3600; t < (long)hist24.end; t += 3600) {
        time_t tt = t;
        struct tm* lt = localtime(&tt);
        if (lt->tm_hour % 6) continue;
        int gx = x0 + (int)((t - start) * (x1 - x0) / spanSec);
        for (int y = y0; y < y1; y += 6) tft.drawFastVLine(gx, y, 3, C_LINE);
        char hl[8];
        snprintf(hl, sizeof(hl), "%02d:00", lt->tm_hour);
        txt(hl, gx, y1 + 4, F_S, C_TEXT2, C_CARD, TC_DATUM, 0, false);
    }

    // Полупрозрачная заливка: от линии вниз, прозрачность растёт к низу. Рисуем полосами
    // по 4 px, у каждой полосы свой цвет — это быстрее, чем по пикселю.
    const int BAND = 4;
    auto X = [&](int i) { return x0 + i * (x1 - x0) / (HIST_POINTS - 1); };
    for (int i = 0; i < HIST_POINTS - 1; i++) {
        if (v[i] == NO_VAL || v[i + 1] == NO_VAL) continue;
        int xa = X(i), xb = X(i + 1);
        for (int x = xa; x < xb || (i == HIST_POINTS - 2 && x == xb); x++) {
            int yv = Y(v[i] + (v[i + 1] - v[i]) * (x - xa) / max(1, xb - xa));
            for (int y = yv; y < y1; ) {
                int band = (y - y0) / BAND;
                int yEnd = min(y1, y0 + (band + 1) * BAND);
                int a = 120 - (y - y0) * 100 / max(1, y1 - y0);   // 120 вверху -> 20 внизу (из 256)
                tft.drawFastVLine(x, y, yEnd - y, lerp565(C_CARD, st.color, a));
                y = yEnd;
            }
        }
    }

    // Линия: мягкое свечение + яркая середина в 2 px
    uint16_t glow = lerp565(C_CARD, st.color, 110);
    for (int i = 0; i < HIST_POINTS - 1; i++) {
        if (v[i] == NO_VAL || v[i + 1] == NO_VAL) continue;
        int xa = X(i), xb = X(i + 1), ya = Y(v[i]), yb = Y(v[i + 1]);
        tft.drawLine(xa, ya - 2, xb, yb - 2, glow);
        tft.drawLine(xa, ya + 1, xb, yb + 1, glow);
        tft.drawLine(xa, ya, xb, yb, st.color);
        tft.drawLine(xa, ya - 1, xb, yb - 1, st.color);
    }
    // Последняя точка — кружок
    for (int i = HIST_POINTS - 1; i >= 0; i--) {
        if (v[i] == NO_VAL) continue;
        tft.fillSmoothCircle(X(i), Y(v[i]), 4, st.color, C_CARD);
        tft.fillSmoothCircle(X(i), Y(v[i]), 2, C_CARD, st.color);
        break;
    }

    // Мин и макс за сутки — под заголовком
    int mn = INT16_MAX, mx = INT16_MIN;
    for (int i = 0; i < HIST_POINTS; i++)
        if (v[i] != NO_VAL) { mn = min(mn, (int)v[i]); mx = max(mx, (int)v[i]); }
    char a[16], b[16], mm[48];
    int dec = st.minSpan >= 40 ? 0 : 1;
    fmtNum(a, sizeof(a), mn / 10.0, dec);
    fmtNum(b, sizeof(b), mx / 10.0, dec);
    snprintf(mm, sizeof(mm), "мин %s · макс %s", a, b);
    txt(mm, cx + cw - 14 - curW - 14, cy + 9, F_S, C_DIM, C_CARD, TR_DATUM, 0, false);
}

void drawGraph(bool full) {
    static unsigned long lastDraw = 0;
    static uint32_t shownHash = 0;
    bool due = hist24.ok && millis() - hist24.fetchedAt > HISTORY_REFRESH_MS;
    if (!full && !due) return;
    if (full || due) fetchHistory();
    lastDraw = millis();
    (void)lastDraw;

    // Плановое обновление: если данные и текущие показания те же — экран не трогаем,
    // если изменились — перерисовываются только карточки, без стирания всего экрана
    uint32_t h = hashMix(hist24.end, hist24.ok);
    for (int i = 0; i < HIST_POINTS; i++) h = hashMix(hashMix(h, (uint16_t)hist24.t[i]), (uint16_t)hist24.p[i]);
    h = hashMix(h, indoorFresh() ? (int32_t)lroundf(indoor.t * 10) : -9999);
    h = hashMix(h, baro.present && baro.ok ? (int32_t)lroundf(baro.hpa * 0.750062f) : -9999);
    if (!full && h == shownHash) return;
    shownHash = h;

    if (full) {
        drawChrome();
        drawScreenHeader("За сутки", "каждые 10 минут");
    }

    char live[24], num[16];
    const ChartStyle temp = {"Температура", "дома", "°", C_OBS, 20, 10};
    const ChartStyle pres = {"Давление", "мм рт. ст.", "", C_ACCENT, 40, 10};
    // Текущие значения — прямо с датчиков, если они живы
    const char* tLive = nullptr;
    if (indoorFresh()) {
        fmtNum(num, sizeof(num), indoor.t, 1);
        snprintf(live, sizeof(live), "%s°", num);
        tLive = live;
    }
    drawChartCard(12, 46, W - 24, 128, temp, hist24.t, tLive);

    char liveP[24];
    const char* pLive = nullptr;
    if (baro.present && baro.ok) {
        fmtNum(num, sizeof(num), baro.hpa * 0.750062f, 0);
        snprintf(liveP, sizeof(liveP), "%s", num);
        pLive = liveP;
    }
    drawChartCard(12, 178, W - 24, 128, pres, hist24.p, pLive);
    drawBottomBar();
}

