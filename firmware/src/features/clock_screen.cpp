#include "app/app.h"
#include "features/balance.h"
#include "app/clock_actions.h"
#include "features/notifications_screen.h"
#include "core/power.h"

void drawTime(struct tm* t, bool full) {
    static int8_t digits[6];
    static uint8_t phase[6];
    static unsigned long changed;
    static int colon = -1;
    const int xs[] = {60, 124, 220, 284, 358, 391};
    int values[] = {t->tm_hour, t->tm_min, t->tm_sec};
    unsigned long now = millis();
    if (full || digits[5] != t->tm_sec % 10) changed = now;
    int step = min(3UL, (now - changed) / 40);
    for (int i = 0; i < 6; i++) {
        int d = values[i / 2] / (i % 2 ? 1 : 10) % 10;
        if (full || digits[i] != d) {
            digits[i] = d;
            phase[i] = 0;
        }
        int level = full || !CLOCK_ANIM ? 4 : step + 1;
        if (phase[i] >= level) continue;
        phase[i] = level;
        uint16_t c = i < 4 ? theme.seg : C_ACCENT;
        drawDigit(xs[i], CLOCK_Y + (i < 4 ? 0 : 48), d, i < 4, lerp565(C_BG, c, 96 + level * 40));
    }
    int level = CLOCK_ANIM ? 256 - min(10UL, (now - changed) / 80) * 13 : 256;
    if (full || level != colon) {
        colon = level;
        for (int y : {30, 66})
            tft.fillSmoothCircle(COLON_X, CLOCK_Y + y, 7, lerp565(C_BG, C_ACCENT, level), C_BG);
    }
}

void drawBalanceCard() {
    const int x0 = CARD_X[0], x = x0 + CARD_PAD;
    Balance::drawSummary();
    const bool ws = isStale(M.weatherS, STALE_WEATHER_SEC) || !M.rise[0];
    if (!drawnAlready(x0 + 2, CARD_Y + 2, ws)) {
        drawSunEvent(x, CARD_Y + 60, true, ws ? C_DIM : C_WARN, C_CARD);
        drawSunEvent(x, CARD_Y + 92, false, ws ? C_DIM : C_OBS, C_CARD);
    }
    txt(M.rise[0] ? M.rise : "—:—", x + 32, CARD_Y + 54, F_M, ws ? C_DIM : C_TEXT, C_CARD, TL_DATUM, CARD_IN - 32);
    txt(M.set[0] ? M.set : "—:—", x + 32, CARD_Y + 86, F_M, ws ? C_DIM : C_TEXT, C_CARD, TL_DATUM, CARD_IN - 32);
}

void drawIndoorCard() {
    const int x = CARD_X[1] + CARD_PAD;
    const int xr = CARD_X[1] + CARD_W - CARD_PAD;
    txt("Дома", x, CARD_Y + CARD_LBL, F_S, C_ACCENT, C_CARD);

    bool fresh = indoorFresh();
    char tb[20] = "—", hb[20] = "", nb[16];
    if (indoor.everOk) {
        fmtNum(nb, sizeof(nb), indoor.t, 1);
        snprintf(tb, sizeof(tb), "%s°", nb);
        fmtNum(nb, sizeof(nb), indoor.h, 0);
        snprintf(hb, sizeof(hb), "%s%%", nb);
    }
    txt(tb, x, CARD_Y + CARD_VAL, F_M, fresh ? C_TEXT : C_DIM, C_CARD, TL_DATUM, 76);
    txt(hb, xr, CARD_Y + CARD_VAL + 7, F_S, fresh ? C_ACCENT : C_DIM, C_CARD, TR_DATUM, 48);

    char l2[48] = "", l3[48] = "";
    uint16_t c2 = C_TEXT, c3 = C_TEXT2;
    float d;
    bool trend = pressureTrend(d);
    if (!baro.present) {
        strcpy(l2, "нет BMP280");
        c2 = C_WARN;
    } else if (!baro.ok) {
        strcpy(l2, "BMP молчит");
        c2 = C_WARN;
    } else {
        fmtNum(nb, sizeof(nb), baro.hpa * 0.750062f, 0);
        const char* arrow = !trend ? "" : (d >= 0.8f ? " ↗" : (d <= -0.8f ? " ↘" : " →"));
        snprintf(l2, sizeof(l2), tr("%s мм%s"), nb, arrow);
        if (trend) {
            fmtNum(nb, sizeof(nb), d * 0.750062f, 1, true);
            snprintf(l3, sizeof(l3), tr("%s мм за 3ч"), nb);
        } else {
            strcpy(l3, "сбор данных");
            c3 = C_DIM;
        }
    }
    if (!fresh) {                       // проблема с DHT22 важнее
        strcpy(l3, indoor.everOk ? "DHT молчит" : "нет DHT22");
        c3 = C_WARN;
    }
    txt(l2, x, CARD_Y + CARD_L2, F_S, c2, C_CARD, TL_DATUM, CARD_IN);
    txt(l3, x, CARD_Y + CARD_L3, F_S, c3, C_CARD, TL_DATUM, CARD_IN);
}

void drawForecastLine(Forecast fc) {
    const char* t = "";
    uint16_t c = C_TEXT2;
    switch (fc) {
        case FC_NOBARO:  t = "нет прогноза";    c = C_DIM;   break;
        case FC_COLLECT: t = "сбор данных";     c = C_DIM;   break;
        case FC_STORM:   t = "↓ буря";          c = C_BAD;   break;
        case FC_RAIN:    t = "↓ к осадкам";     c = C_WARN;  break;
        case FC_WORSE:   t = "↘ ухудшение";     c = C_WARN;  break;
        case FC_STEADY:  t = "→ стабильно";     c = C_TEXT2; break;
        case FC_BETTER:  t = "↗ улучшение";     c = C_GOOD;  break;
        case FC_CLEAR:   t = "↑ ясно";          c = C_GOOD;  break;
    }
    txt(t, CARD_X[2] + CARD_PAD, CARD_Y + CARD_L3, F_S, c, C_CARD, TL_DATUM, CARD_IN);
}

void drawOutdoorCard() {
    const int x0 = CARD_X[2];
    const int x = x0 + CARD_PAD;
    txt("На улице", x, CARD_Y + CARD_LBL, F_S, C_ACCENT, C_CARD);

    bool stale = isStale(M.weatherS, STALE_WEATHER_SEC);
    char tb[20] = "—", nb[16];
    if (M.weatherS.has) {
        fmtNum(nb, sizeof(nb), M.temp, 0, true);
        snprintf(tb, sizeof(tb), "%s°", nb);
    }
    txt(tb, x, CARD_Y + CARD_VAL, F_M, stale ? C_DIM : C_TEXT, C_CARD, TL_DATUM, 76);

    uint8_t icon = M.weatherS.has ? M.icon : W_UNKNOWN;
    if (!drawnAlready(x0 + 90, CARD_Y + 12, hashMix(icon, stale))) {
        tft.fillSmoothRoundRect(x0 + 92, CARD_Y + 12, 44, 44, 12, C_BTN, C_CARD);
        drawWeatherIcon(x0 + 114, CARD_Y + 34, icon, stale, C_BTN);
    }

    const char* desc = !M.weatherS.has ? "нет данных" : (M.desc[0] ? tr(M.desc) : weatherText(M.icon));
    useFont(F_S);
    if (tft.textWidth(desc) > CARD_IN) desc = weatherText(M.icon);
    txt(desc, x, CARD_Y + CARD_L2, F_S, stale ? C_DIM : C_TEXT2, C_CARD, TL_DATUM, CARD_IN);
    drawForecastLine(pressureForecast());
}

void drawStatusBar() {
    char buf[96] = "";
    if (decorToday()) snprintf(buf, sizeof(buf), "%s", decorGreeting(decorToday()));
#if HOLIDAY_DEBUG
    // отладка: справа от кнопки DEBUG — номер и что сейчас показано
    char d[96];
    if (holidayDbg == 0) snprintf(d, sizeof(d), "0/%d: %s", HDBG_COUNT - 1, decorName(0));
    else snprintf(d, sizeof(d), "%d/%d: %s", holidayDbg, HDBG_COUNT - 1, buf[0] ? buf : decorName(holidayDbg));
    strlcpy(buf, d, sizeof(buf));
    const int x0 = DBG_BTN_X + DBG_BTN_W + 8, wMax = SET_BTN_X - 6 - x0;
    useFont(F_S);
    while (buf[0] && tft.textWidth(buf) > wMax) {          // длинное — обрезать, не заезжая на шестерёнку
        int l = strlen(buf) - 1;
        while (l > 0 && (buf[l] & 0xC0) == 0x80) l--;
        buf[l] = '\0';
    }
    txt(buf, x0, FOOTER_Y, F_S, C_WARN, C_BG, TL_DATUM, wMax);
#else
    txt(buf, CX, FOOTER_Y, F_S, C_WARN, C_BG, TC_DATUM, 2 * (SET_BTN_X - 6 - CX));   // не заезжая на шестерёнку
#endif
}

void drawDebugButton() {
    const uint16_t bg = RGB(255, 140, 0), fg = RGB(20, 20, 20);
    tft.fillRoundRect(DBG_BTN_X, DBG_BTN_Y, DBG_BTN_W, DBG_BTN_H, 8, bg);
    useFont(F_S);
    txt("DEBUG ▶", DBG_BTN_X + DBG_BTN_W / 2, DBG_BTN_Y + (DBG_BTN_H - tft.fontHeight()) / 2, F_S, fg, bg, TC_DATUM, 0, false);
}

void drawDateLine(struct tm* t) {
    int year = t->tm_year + 1900, month = t->tm_mon + 1, day = t->tm_mday;
    bool weekend = (t->tm_wday == 0 || t->tm_wday == 6);
    int kind = holidayKindOn(year, month, day);

    char dn[8], rest[48];
    const char* wd = dayNames[t->tm_wday];
    snprintf(dn, sizeof(dn), "%d", day);
    snprintf(rest, sizeof(rest), " %s %d", monthsGen[t->tm_mon], year);

    useFont(F_M);
    int wWd = tft.textWidth(wd), wCm = tft.textWidth(", "), wDn = tft.textWidth(dn), wRest = tft.textWidth(rest);
    int x = CX - (wWd + wCm + wDn + wRest) / 2;
    tft.fillRect(20, DATE_Y, W - 40, tft.fontHeight(), C_BG);
    txt(wd, x, DATE_Y, F_M, weekend ? C_HOLIDAY : C_ACCENT);
    txt(", ", x + wWd, DATE_Y, F_M, C_TEXT2);
    txt(dn, x + wWd + wCm, DATE_Y, F_M, kind == HK_PUBLIC ? C_HOLIDAY : (kind == HK_OBS ? C_OBS : C_TEXT2));
    txt(rest, x + wWd + wCm + wDn, DATE_Y, F_M, C_TEXT2);
}

void drawNetButton() {
    uint16_t c = netColor(linkOk ? netSum.level : NL_UNKNOWN);
    int x = ClockActions::globeX;
    int w = ClockActions::globeW;
    if (drawnAlready(x, NET_BTN_Y, c)) return;
    drawGlobe(x + w / 2, NET_BTN_Y + NET_BTN_H / 2, 12, c, C_CARD);
}

static void drawPower() {
    using namespace ClockActions;
    const bool battery = Power::onBattery();
    const unsigned pct = Power::percent();
    const unsigned long minutes = Power::outageMinutes();
    uint32_t key = battery ? hashMix(pct, minutes) : 0xA123;
    if (drawnAlready(timerX + 1, NET_BTN_Y + 1, key)) return;
    panel(timerX, NET_BTN_Y, timerW, NET_BTN_H);
    const int x = timerX + 8, y = NET_BTN_Y + 10;
    if (!battery) {
        tft.fillTriangle(x + 10, y, x + 3, y + 10, x + 9, y + 10, C_GOOD);
        tft.fillTriangle(x + 9, y + 7, x + 15, y + 7, x + 5, y + 19, C_GOOD);
    } else {
        tft.drawRoundRect(x, y + 3, 21, 12, 2, C_TEXT);
        tft.fillRect(x + 21, y + 7, 2, 4, C_TEXT);
        int width = (17 * pct + 99) / 100;
        if (width) tft.fillRect(x + 2, y + 5, width, 8, pct <= 20 ? C_BAD : C_GOOD);
        char text[20];
        if (minutes < 6000UL)
            snprintf(text, sizeof(text), "%luh%02lum", minutes / 60, minutes % 60);
        else
            snprintf(text, sizeof(text), "%lud%luh", minutes / 1440, minutes / 60 % 24);
        txt(text, timerX + 53, NET_BTN_Y + 18, F_S, C_TEXT, C_CARD, MC_DATUM);
    }
}

static void drawCountdown() {
    using namespace ClockActions;
    long left = tmrLeft();
    int minutes = (left + 59) / 60;
    int angle = tmr.setSec ? 360L * left / tmr.setSec : 0;
    uint16_t color = left <= 60 ? C_BAD : C_ACCENT;
    constexpr int x = timerX + 15, y = 28;
    if (!drawnAlready(x, y, angle * 2 + (left <= 60))) {
        tft.drawWideLine(x - 3, y - 12, x + 3, y - 12, 2.5, C_TEXT, C_CARD);
        tft.drawWideLine(x, y - 12, x, y - 9, 2, C_TEXT, C_CARD);
        tft.drawWideLine(x + 6, y - 6, x + 8, y - 8, 2.5, C_TEXT, C_CARD);
        tft.fillSmoothCircle(x, y, 10, C_TEXT, C_CARD);
        tft.fillSmoothCircle(x, y, 8, C_CARD, C_TEXT);
        if (angle == 360) tft.fillSmoothCircle(x, y, 6, color, C_CARD);
        else if (angle) tft.drawArc(x, y, 6, 0, 180, (180 + angle) % 360, color, C_CARD);
        float rad = angle * DEG_TO_RAD;
        tft.drawWideLine(x, y, x + 6 * sinf(rad), y - 6 * cosf(rad), 2, C_TEXT, C_CARD);
        tft.fillSmoothCircle(x, y, 2, C_TEXT, C_CARD);
    }
    if (!drawnAlready(timerX + 30, y, minutes)) {
        char text[8];
        snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
        txt(text, timerX + 54, 26, F_S, color, C_CARD, MC_DATUM);
    }
}

void drawClock(struct tm* t, bool full) {
    static Decor decorShown = DEC_NONE;          // праздник начался/кончился — перерисовать экран
    if (decorToday() != decorShown) {
        decorShown = decorToday();
        full = true;
    }
    static int lastDay = -1;
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    static bool weatherStale = false;
    static uint32_t indoorVer = 0;
    static bool indoorWasFresh = false;

    if (full) {
        drawChrome();
        panel(6, 8, 44, 36);
        drawQuoteIcon(QUOTE_ICON_X + 3, QUOTE_ICON_Y + 3, C_ACCENT, C_CARD);
        panel(ClockActions::globeX, NET_BTN_Y, ClockActions::globeW, NET_BTN_H);
        panel(ClockActions::timerX, NET_BTN_Y, ClockActions::timerW, NET_BTN_H);
        panel(ClockActions::bellRunX, NET_BTN_Y,
              ClockActions::bellW, NET_BTN_H);
        tft.fillSmoothRoundRect(SET_BTN_X, SET_BTN_Y, SET_BTN_W, SET_BTN_H, 10, C_CARD, C_BG);
        drawGear(SET_BTN_X + SET_BTN_W / 2, SET_BTN_Y + SET_BTN_H / 2, 10, C_TEXT2, C_CARD);
        for (int i = 0; i < 3; i++) {
            panel(CARD_X[i], CARD_Y, CARD_W, CARD_H);
            if (i) tft.drawFastHLine(CARD_X[i] + CARD_PAD, CARD_Y + 65, CARD_IN, C_LINE);
        }
        lastDay = -1;
    }

    if (t->tm_mday != lastDay) {
        lastDay = t->tm_mday;
        drawDateLine(t);
    }

    drawTime(t, full);
    if (tmr.running) drawCountdown();
    else drawPower();

    static uint32_t baroVer = 0;
    static Forecast lastFc = FC_NOBARO;

    bool inFresh = indoorFresh();
    if (full || indoorVer != indoor.version || baroVer != baro.version || inFresh != indoorWasFresh) {
        indoorVer = indoor.version;
        baroVer = baro.version;
        indoorWasFresh = inFresh;
        drawIndoorCard();
    }

    Forecast fc = pressureForecast();
    if (!full && fc != lastFc) drawForecastLine(fc);
    lastFc = fc;

    uint32_t prevVer = ver;
    if (needsUpdate(full, ver, lastAge)) {
        drawNetButton();   // шарик: связь с сервером и итог Internet checker
        drawBalanceCard();
        drawStatusBar();

        bool ws = isStale(M.weatherS, STALE_WEATHER_SEC);
        if (full || ver != prevVer || ws != weatherStale) {
            weatherStale = ws;
            drawOutdoorCard();
        }
    }
    drawBellButton();
    if (decorToday()) decorDraw(decorToday(), full);
#if HOLIDAY_DEBUG
    if (full) drawDebugButton();                // поверх украшений в углу
#endif
}

