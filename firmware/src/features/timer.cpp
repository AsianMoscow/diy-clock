#include "app/app.h"
#include "features/notifications_screen.h"

TimerState tmr;

long tmrLeft() {
    if (!tmr.running) return tmr.remain;
    long ms = (long)(tmr.endMs - millis());
    return ms <= 0 ? 0 : (ms + 999) / 1000;
}

void drawTimerDigits(bool force, bool visible ) {
    long left = tmr.done ? 0 : tmrLeft();
    if (!force && left == tmr.shown) return;
    long previous = tmr.shown;
    tmr.shown = left;
    uint16_t c = !visible ? C_BG : tmr.done ? C_BAD : tmr.running ? C_ACCENT : C_TEXT;
    for (int i = 0; i < 3; i++) {
        int unit = i == 0 ? 3600 : i == 1 ? 60 : 1;
        int pair = left / unit % 60, old = previous / unit % 60;
        if (force || pair / 10 != old / 10) drawDigit(TMR_CX[i] - 32, TMR_DIG_Y, pair / 10, false, c);
        if (force || pair % 10 != old % 10) drawDigit(TMR_CX[i] + 2, TMR_DIG_Y, pair % 10, false, c);
        if (force && i) {
            for (int y : {15, 33}) tft.fillSmoothCircle(TMR_CX[i] - 65, TMR_DIG_Y + y, 4, c, C_BG);
        }
    }
    const int width = 400;
    int progress = tmr.setSec ? width * (tmr.setSec - left) / tmr.setSec : 0;
    if (force) tft.fillSmoothRoundRect(40, 202, width, 8, 4, C_LINE, C_BG);
    if (progress >= 8) tft.fillSmoothRoundRect(40, 202, progress, 8, 4, tmr.done ? C_BAD : C_ACCENT, C_LINE);
}

void drawTimerKey(int i, bool pressed) {
    uint16_t bg = i == 6 ? (tmr.running ? C_BAD : C_ACCENT) : i < 6 && tmr.running ? C_CARD : C_BTN;
    bool disabled = i == 6 && !tmr.running && !tmr.remain;
    if (disabled) bg = C_BTN;
    if (pressed && !disabled) bg = lerp565(bg, C_TEXT, 80);
    if (i < 6) {
        calButton(TMR_CX[i % 3] - TMR_PM_W / 2, i < 3 ? TMR_PLUS_Y : TMR_MINUS_Y,
                  TMR_PM_W, TMR_PM_H, i < 3 ? "+" : "−", bg, tmr.running ? C_DIM : C_ACCENT);
    } else if (i == 6) {
        calButton(40, TMR_BTN_Y, 240, TMR_BTN_H, tmr.running ? "Пауза" : "Старт", bg, disabled ? C_DIM : C_BG);
    } else {
        calButton(296, TMR_BTN_Y, 144, TMR_BTN_H, "Сброс", bg, C_TEXT);
    }
}

void drawTimerButtons() {
    for (int i = 0; i < 8; ++i) drawTimerKey(i, false);
}

void drawTimerStatus() {
    const char* t = tmr.done ? "Время вышло! Коснитесь экрана" : (tmr.running ? "идёт отсчёт" : (tmr.remain != tmr.setSec ? "пауза" : ""));
    txt(t, CX, 282, F_S, tmr.done ? C_BAD : C_TEXT2, C_BG, TC_DATUM, 364);
}

void drawTimer(bool full) {
    if (full) {
        drawChrome();
        drawTitle("Таймер");
        const char* labels[] = {"Часы", "Минуты", "Секунды"};
        for (int i = 0; i < 3; ++i)
            txt(labels[i], TMR_CX[i], 42, F_S, C_TEXT2, C_BG, TC_DATUM);
        drawTimerButtons();
        drawTimerStatus();
        drawTimerDigits(true);
        return;
    }
    if (tmr.done) {                                    // мигание, пока не коснутся
        static unsigned long lastBlink = 0;
        static bool on = true;
        if (millis() - lastBlink >= 500) {
            lastBlink = millis();
            on = !on;
            drawTimerDigits(true, on);
        }
        return;
    }
    drawTimerDigits(false);
}

void tmrTick() {
    if (!tmr.running || tmrLeft() > 0) return;
    tmr.running = false;
    tmr.done = true;
    tmr.remain = tmr.setSec;
    if (dv.open) freeDayView();                        // закрыть окна — показать, что время вышло
    pop = POP_NONE;
    qs.open = nw.open = st.open = calOpen = false;
    notificationsForceClose();
    menuOpen = false;
    current = S_TIMER;
    drawCurrent(true);
}

int timerIndex(int x, int y) {
    if (y >= TMR_BTN_Y && y < TMR_BTN_Y + TMR_BTN_H) {
        if (x >= 40 && x < 280) return tmr.running || tmr.remain ? 6 : -1;
        if (x >= 296 && x < 440) return 7;
    }
    if (tmr.running) return -1;
    for (int i = 0; i < 3; i++) {
        if (x < TMR_CX[i] - TMR_PM_W / 2 || x >= TMR_CX[i] + TMR_PM_W / 2) continue;
        if (y >= TMR_PLUS_Y && y < TMR_PLUS_Y + TMR_PM_H) return i;
        if (y >= TMR_MINUS_Y && y < TMR_MINUS_Y + TMR_PM_H) return i + 3;
    }
    return -1;
}

void timerTap(int x, int y) {
    if (tmr.done) {                                    // любое касание гасит сигнал
        tmr.done = false;
        drawCurrent(true);
        return;
    }
    int key = timerIndex(x, y);
    if (key < 0) return;
    if (key >= 6) {
        if (key == 6) {                                // Старт / Пауза
            if (tmr.running) {
                tmr.remain = tmrLeft();
                tmr.running = false;
            } else if (tmr.remain > 0) {
                tmr.endMs = millis() + tmr.remain * 1000UL;
                tmr.running = true;
            }
        } else {                                       // Сброс
            tmr.running = false;
            tmr.remain = tmr.setSec;
        }
        drawTimerButtons();
    } else {
        static const long STEP[] = {3600, 60, 1, -3600, -60, -1};
        long v = tmr.remain + STEP[key];
        bool wasZero = !tmr.remain;
        tmr.remain = tmr.setSec = constrain(v, 0L, TMR_MAX);
        if (wasZero != !tmr.remain) drawTimerKey(6, false);
    }
    drawTimerStatus();
    drawTimerDigits(true);
}

