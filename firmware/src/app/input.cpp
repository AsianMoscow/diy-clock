#include "app/app.h"
#include "features/balance.h"
#include "app/home_graph.h"
#include "app/clock_actions.h"
#include "features/power_graph.h"
#include "features/notifications_screen.h"
#include "features/planets.h"

MainTouch mt;

bool weekHit(int x, int y) {
    return current == S_LOSSES && lossUnlocked && x >= 12 && x < 468 && y >= 52 && y < 128;
}

void mainTap(int tx, int ty) {
    if (menuOpen) return menuTouch(tx, ty);
    if (notificationsOpen()) return notificationsTouch(tx, ty);
    if (qs.open) return quotesTouch(tx, ty);
    if (nw.open) return netTouch(tx, ty);
    if (st.open) return settingsTouch(tx, ty);
    if (pop == POP_WEEK) {
        pop = POP_NONE;
        return drawCurrent(true);
    }
    if (pop == POP_BALANCE || pop == POP_PAY) {
        if (Balance::actionHit(tx, ty)) return openPopup(pop == POP_PAY ? POP_BALANCE : POP_PAY);
        return closePopup();
    }
    if (pop) return closePopup();
    if (calOpen) return calendarTouch(tx, ty);
    if (weekHit(tx, ty)) return openPopup(POP_WEEK);
    if (current == S_TIMER && tmr.done) return timerTap(tx, ty);
    if (current == S_POWER) {
        if (ty >= 280 && !PowerGraph::resetHit(tx, ty)) {
            current = S_CLOCK;
            return drawCurrent(true);
        }
        return PowerGraph::tap(tx, ty);
    }
    if (current == S_CLOCK && ClockActions::powerHit(tx, ty)) {
        PowerGraph::open();
        current = S_POWER;
        return drawCurrent(true);
    }
    if (current != S_GRAPH && tx < MENU_CORNER && ty >= MENU_TAP_Y) {   // кнопка меню слева снизу (на всех экранах кроме графиков)
        openMenu();
        return;
    }
    if (current != homeScreen() && current != S_GRAPH && ty >= HOME_TAP_Y && tx >= MENU_CORNER) {
        current = homeScreen();                   // нижняя полоса — закрыть экран и вернуться домой
        drawCurrent(true);
        return;
    }
    if (current == S_PLANETS) {
        Planets::tap(tx, ty);
    } else if (current == S_TIMER) {
        timerTap(tx, ty);
    } else if (current == S_CALC) {
        calcTap(tx, ty);
    } else if (current == S_GRAPH) {
        if (HomeGraph::tap(tx, ty)) return;
        current = homeScreen();
        drawCurrent(true);
    } else if (current == S_CLOCK && ty >= CARD_Y && ty < CARD_Y + CARD_H &&
               tx >= CARD_X[1] && tx < CARD_X[1] + CARD_W) {
        HomeGraph::open();
        current = S_GRAPH;
        drawCurrent(true);
    } else if (current == S_CLOCK && tx < 56 && ty < 56) {
        openQuotes();
    } else if (current == S_CLOCK && ClockActions::hit(tx, ty, tmr.running) == ClockActions::timer) {
        current = S_TIMER;
        drawCurrent(true);
    } else if (current == S_CLOCK && ClockActions::hit(tx, ty, tmr.running) == ClockActions::bell) {
        openNotifications();
    } else if (current == S_CLOCK && ClockActions::hit(tx, ty, tmr.running) == ClockActions::network) {
        openNet();
    } else if (current == S_CLOCK && tx >= W - 56 && ty >= MENU_TAP_Y) {
        openSettings();
#if HOLIDAY_DEBUG
    } else if ((current == S_CLOCK || current == S_NEWYEAR) && tx < DBG_BTN_X + DBG_BTN_W + 8 && ty >= DBG_BTN_Y - 10) {
        holidayDbg = (holidayDbg + 1) % HDBG_COUNT;   // отладка: следующий праздник
        current = homeScreen();
        drawCurrent(true);
#endif
    } else if (current == S_CLOCK && ty >= CARD_Y && ty < CARD_Y + CARD_H &&
               tx >= CARD_X[0] && tx < CARD_X[0] + CARD_W) {
        openPopup(POP_BALANCE);          // карточка баланса — подробности
    } else if (current == S_CLOCK && ty >= CARD_Y && ty < CARD_Y + CARD_H &&
               tx >= CARD_X[2] && tx < CARD_X[2] + CARD_W) {
        openPopup(POP_WEATHER);          // карточка «На улице» — прогноз на день
    } else if (current == S_CLOCK && ty < CARD_Y) {
        openCalendar();
    }
}

bool overlayOpen() {
    return menuOpen || qs.open || nw.open || st.open || pop || calOpen || notificationsOpen();
}

int touchKey(int x, int y) {
    if (menuOpen) return menuIndex(x, y);
    if (pop == POP_BALANCE || pop == POP_PAY) return Balance::actionHit(x, y);
    if (st.open || nw.open) {
        if (st.open ? st.confirm : nw.confirm) return dialogOkHit(x, y);
        if (st.open) {
            int li = langIndexAt(x, y);
            if (li >= 0) return 90 + li;
        }
        if (st.open && y >= ST_SW_Y - 6 && y < ST_SW_Y + ST_SW_H + 6)
            return x < 14 ? -1 : (x - 14) / (ST_SW_W + ST_SW_GAP);
        if (nw.open && nw.speed && y < S_TAB_Y + S_TAB_H + 6) return x < S_TAB2_X - 3;
        if (y < N_BTN_Y - 6) return -1;
        if (st.open) return 10 + (x >= ST_CLOSE_X);
        if (nw.qr) return 10 + (x >= N_CLOSE_X);
        if (nw.speed) return 10 + (x >= S_AGAIN_X - 4) + (x >= S_CLOSE_X);
        return 10 + (x >= N_QR_X - 4) + (x >= N_SP_X - 4) + (x >= N_RB_X - 4) + (x >= N_CLOSE_X);
    }
    if (qs.open) return y < Q_BTN_Y - 6 ? -1 : (x >= 84) + (x >= 242) + (x >= 314) + (x >= 318);
    if (calOpen && !cal.calc) {
        if (x >= PNL_X) {
            if (y >= PNL_BTN_Y - 4) return 60 + (x >= PNL_X + PNL_W / 2);
            if (x >= CALC_X - 8 && y < CALC_Y + CALC_S + 8) return 62;
            if (y < PNL_Y + 101) return 63;
            return y >= PNL_FACTS_Y - 4 ? 64 : 65;
        }
        if (y < CAL_HDR_Y + CAL_HDR_H + 6)
            return 70 + (x >= CAL_X0 + CAL_BTN_W + 4) + (x > CAL_X0 + CAL_GW - CAL_BTN_W - 4);
        if (x < CAL_X0 || x >= CAL_X0 + CAL_GW) return -1;
        if (cal.view == CV_DAYS)
            return y < CAL_GRID_Y ? -1 : (y - CAL_GRID_Y) / CAL_ROWH * 7 + (x - CAL_X0) / CAL_COLW;
        return periodIndex(x, y);
    }
    if (overlayOpen() || tmr.done) return -1;
    if (current == S_GRAPH) return HomeGraph::hit(x, y);
    if (current == S_POWER) return PowerGraph::hit(x, y);
    if (current == S_CLOCK && ClockActions::powerHit(x, y)) return 8;
    if (weekHit(x, y)) return 80;
    if (x < MENU_CORNER && y >= MENU_TAP_Y) return -2;
    if (y >= HOME_TAP_Y && current != homeScreen()) return -3;
    if (current == S_PLANETS) return Planets::hit(x, y);
    if (current == S_CALC) return calcIndex(x, y);
    if (current == S_TIMER) return timerIndex(x, y);
    if (current == S_CLOCK) {
        if (y < 56 && x < 56) return 0;
        int action = ClockActions::hit(x, y, tmr.running);
        if (action >= 0) return action;
        if (y >= MENU_TAP_Y && x >= W - 56) return 2;
        if (y < CARD_Y) return 3;
        for (int i = 0; i < 3; i++)
            if (y < CARD_Y + CARD_H && x >= CARD_X[i] && x < CARD_X[i] + CARD_W) return 4 + i;
    }
    return -1;
}

void touchFeedback(bool pressed) {
    if (mt.key < 0) return;
    if (menuOpen && mt.key < menuCount) drawMenuTile(mt.key, pressed);
    else if (!overlayOpen() && current == S_CALC) drawCalcKey(mt.key, pressed);
    else if (!overlayOpen() && current == S_TIMER) drawTimerKey(mt.key, pressed);
}

bool mainTouchPoll(bool& countdownShown) {
    uint16_t x = 0, y = 0;
    const unsigned long now = millis();
    if (mt.down && mt.frame != fullDraws) {  // например, таймер закончился под пальцем
        mt.done = true;
        mt.hold = false;
    }
    if (tft.getTouch(&x, &y)) {
        mt.lastSeen = now;
        if (!mt.down) {
            if (countdownShown) {
                countdownShown = false;
                drawCurrent(true);
            }
            mt = MainTouch();
            mt.down = true;
            mt.frame = fullDraws;
            mt.x0 = x;
            mt.y0 = y;
            mt.key = touchKey(x, y);
            mt.lastSeen = now;
            mt.hold = !overlayOpen() && eyeHit(x, y);
            if (mt.hold) eyeHoldStart();
            else touchFeedback(true);
            return true;
        }
        if (mt.hold) {
            if (!eyeHit(x, y)) {                      // палец съехал с глаза
                mt.hold = false;
                mt.done = true;
                eyeHoldCancel();
            } else if (eyeHoldTick()) {
                mt.hold = false;
                mt.done = true;
            }
        } else if (!mt.done && (abs(int(x) - mt.x0) > TAP_SLOP || abs(int(y) - mt.y0) > TAP_SLOP ||
                               touchKey(x, y) != mt.key)) {
            mt.done = true;
            touchFeedback(false);
        }
        return true;
    }
    if (mt.down && now - mt.lastSeen > TOUCH_RELEASE_MS) {   // палец убран
        mt.down = false;
        if (mt.hold) eyeHoldCancel();
        else if (!mt.done) {
            touchFeedback(false);
            mainTap(mt.x0, mt.y0);
        }
        return true;
    }
    if (mt.down && mt.hold) {                         // короткий «пропуск» касания не рвёт удержание
        if (eyeHoldTick()) {
            mt.hold = false;
            mt.done = true;
        }
    }
    return mt.down;
}

