#include "app/app.h"
#include "features/balance.h"
#include "features/notifications_screen.h"
#include "features/planets.h"
#include "features/power_graph.h"

uint32_t fullDraws = 0;       // сколько раз экран перерисовывался целиком (см. loop)

Screen current = S_CLOCK;

bool calOpen = false;   // окно календаря открыто поверх экранов (касание часов)

void drawCurrent(bool full) {
    if (full) {
        if (current != S_PLANETS) Planets::leave();
        drawCacheReset();         // экран будет нарисован заново — кэш элементов недействителен
        fullDraws++;
    }
    if (menuOpen) {               // меню поверх экрана: фоновые кадры экран не перерисовывают
        if (full) drawMenu();
        return;
    }
    if (current != S_LOSSES) lossUnlocked = false;
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    if (notificationsOpen()) {
        drawNotifications(full);
        return;
    }
    if (qs.open) {
        if (full) drawQuotes();
        return;
    }
    if (nw.open) {
        drawNet(full);
        return;
    }
    if (st.open) {
        drawSettings(full);
        return;
    }
    if (pop == POP_BALANCE || pop == POP_PAY) {
        if (full) Balance::draw(pop == POP_PAY);
        else if (pop == POP_BALANCE) Balance::tick();
        return;
    }
    if (pop) {
        if (full) drawPopup();
        return;
    }
    if (dv.open) {
        if (full) drawDayView();
        return;
    }
    if (calOpen) {
        drawCalendar(t, full);
        return;
    }
    switch (current) {
        case S_CLOCK:    drawClock(t, full); break;
        case S_NEWYEAR:  drawNewYear(full); break;
        case S_PLANETS:  Planets::draw(full); break;
        case S_TIMER:    drawTimer(full); break;
        case S_CALC:     drawCalc(full); break;
        case S_GRAPH:    drawGraph(full); break;
        case S_POWER:    PowerGraph::draw(full); break;
        case S_RATES:    drawRates(full); break;
        case S_MARKETS:  drawMarkets(full); break;
        case S_LOSSES:   drawLosses(full); break;
        default: break;
    }
}

void drawCountdown(unsigned long leftMs) {
    tft.fillSmoothCircle(CD_X, CD_Y, CD_R + 2, C_CARD, C_BG);
    int end = 360 * (int)leftMs / (int)COUNTDOWN_MS;          // доля оставшегося времени, по часовой с 12 часов
    tft.drawSmoothArc(CD_X, CD_Y, CD_R, CD_R - 3, 0, 360, C_LINE, C_CARD, false);
    if (end > 0) {
        int a0 = 180, a1 = 180 + end;                           // в TFT_eSPI 0° — низ, 180° — верх
        if (a1 <= 360) tft.drawSmoothArc(CD_X, CD_Y, CD_R, CD_R - 3, a0, a1, C_ACCENT, C_CARD, false);
        else {
            tft.drawSmoothArc(CD_X, CD_Y, CD_R, CD_R - 3, a0, 360, C_ACCENT, C_CARD, false);
            if (a1 - 360 > 0) tft.drawSmoothArc(CD_X, CD_Y, CD_R, CD_R - 3, 0, a1 - 360, C_ACCENT, C_CARD, false);
        }
    }
    char b[4];
    snprintf(b, sizeof(b), "%lu", (leftMs + 999) / 1000);
    useFont(F_S);
    txt(b, CD_X, CD_Y - tft.fontHeight() / 2 + 1, F_S, C_TEXT, C_CARD, TC_DATUM);
}

