#include "app/app.h"
#include "core/diagnostics.h"
#include "app/clock_actions.h"
#include "core/inet_state.h"
#include "core/notifications.h"
#include "features/notifications_screen.h"

namespace {
bool open = false;
int scroll = 0;
uint32_t lastVer = 0xFFFFFFFFu;
NetLevel lastLevel = NL_UNKNOWN;

constexpr int NTC_CARD_X = 16, NTC_CARD_Y = 52, NTC_CARD_W = W - 32, NTC_CARD_H = 196;
constexpr int NTC_ROW_H = 46, NTC_VISIBLE = 4;
constexpr int NTC_LIST_X = NTC_CARD_X + 16;
constexpr int NTC_TEXT_X = NTC_LIST_X + 26;
constexpr int NTC_BLIST_RIGHT = NTC_CARD_X + NTC_CARD_W - 16;
constexpr int NTC_BAR_X = NTC_CARD_X + NTC_CARD_W - 14;
constexpr int NTC_LIST_Y = NTC_CARD_Y + 7;
constexpr int NTC_TEXT_W = NTC_BAR_X - 18 - NTC_TEXT_X;
constexpr int NTC_BTN_Y = 264, NTC_BTN_H = 40;
constexpr int NTC_CLEAR_X = 16, NTC_CLEAR_W = 150;
constexpr int NTC_CLOSE_X = 318;
}

static void trimTo(char* s, FontId f, int maxW) {
    useFont(f);
    while (s[0] && tft.textWidth(s) > maxW) {
        int l = strlen(s) - 1;
        while (l > 0 && (s[l] & 0xC0) == 0x80) l--;
        s[l] = '\0';
    }
}

static void fmtDur(uint32_t sec, char* out, size_t n) {
    if (sec < 60) snprintf(out, n, tr("%lu с"), (unsigned long)sec);
    else if (sec < 3600) snprintf(out, n, tr("%lu мин"), (unsigned long)(sec / 60));
    else if (sec < 86400) snprintf(out, n, tr("%lu ч %lu мин"), (unsigned long)(sec / 3600), (unsigned long)(sec % 3600 / 60));
    else snprintf(out, n, tr("%lu дн %lu ч"), (unsigned long)(sec / 86400), (unsigned long)(sec % 86400 / 3600));
}

static void drawBell(int cx, int cy, uint16_t c, uint16_t bg) {
    tft.fillSmoothCircle(cx, cy - 4, 7, c, bg);       // купол
    tft.fillRect(cx - 7, cy - 4, 14, 8, c);             // тело
    tft.fillTriangle(cx - 10, cy + 5, cx - 7, cy - 3, cx + 7, cy - 3, c);   // раструб
    tft.fillTriangle(cx - 10, cy + 5, cx + 10, cy + 5, cx + 7, cy - 3, c);
    tft.fillSmoothCircle(cx, cy - 11, 2, c, bg);        // язычок сверху
    tft.fillSmoothCircle(cx, cy + 8, 2, c, bg);         // молоточек
}

static void drawHeaderCount() {
    char b[40];
    uint8_t n = notifyCount();
    snprintf(b, sizeof(b), tr("%u %s"), n, plural(n, "событие", "события", "событий"));
    txt(b, W - 16, 25, F_S, C_TEXT2, C_BG, TR_DATUM, 180);
}

static void drawHeaderState() {
    NetLevel lv = inetStateNow().level;
    const char* s = "нет данных";
    uint16_t c = C_DIM;
    if (lv == NL_OK) { s = "есть"; c = C_GOOD; }
    else if (lv == NL_PARTIAL) { s = "с перебоями"; c = C_WARN; }
    else if (lv == NL_DOWN) { s = "нет"; c = C_BAD; }
    char b[48];
    snprintf(b, sizeof(b), tr("Интернет: %s"), tr(s));
    txt(b, W - 16, 1, F_S, c, C_BG, TR_DATUM, 210);
}

static void drawButtons() {
    bool any = notifyCount() > 0;
    calButton(NTC_CLEAR_X, NTC_BTN_Y, NTC_CLEAR_W, NTC_BTN_H, "Очистить", C_BTN, any ? C_TEXT : C_DIM, F_S);
    calButton(NTC_CLOSE_X, NTC_BTN_Y, W - 16 - NTC_CLOSE_X, NTC_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

static void drawList() {
    panel(NTC_CARD_X, NTC_CARD_Y, NTC_CARD_W, NTC_CARD_H);
    uint8_t total = notifyCount();
    if (!total) {
        txt("Нет уведомлений", CX, NTC_CARD_Y + 76, F_M, C_TEXT, C_CARD, TC_DATUM);
        txt("Ошибки и сбои появятся здесь", CX, NTC_CARD_Y + 112, F_S, C_TEXT2, C_CARD, TC_DATUM);
        return;
    }
    int maxScroll = max(0, (int)total - NTC_VISIBLE);
    scroll = constrain(scroll, 0, maxScroll);
    for (int r = 0; r < NTC_VISIBLE; r++) {
        int idx = scroll + r;
        if (idx >= total) break;
        const Notice& n = notifyAt(idx);
        int ry = NTC_LIST_Y + r * NTC_ROW_H;
        tft.fillSmoothCircle(NTC_LIST_X + 8, ry + 23, 6, noticeColor(n.type), C_CARD);
        char title[48];
        noticeTitle(n.type, title, sizeof(title));
        if (n.type == NT_MEMORY && notifyReasonAt(idx))
            snprintf(title, sizeof(title), "%s: %s", tr("Мало памяти"),
                     tr(memOpName(notifyReasonAt(idx))));
        trimTo(title, F_S, NTC_TEXT_W);
        txt(title, NTC_TEXT_X, ry + 1, F_S, C_TEXT, C_CARD, TL_DATUM);
        char meta[96];
        if (n.at) {
            time_t tt = (time_t)n.at;
            struct tm* lt = localtime(&tt);
            snprintf(meta, sizeof(meta), "%02d:%02d", lt->tm_hour, lt->tm_min);
        } else {
            strlcpy(meta, "--:--", sizeof(meta));
        }
        if (n.repeats > 1) {
            size_t l = strlen(meta);
            snprintf(meta + l, sizeof(meta) - l, tr(" · повтор ×%u"), (unsigned)n.repeats);
        }
        if (n.type == NT_POWER_UP || n.type == NT_POWER_BOOT_UP) {
            size_t l = strlen(meta);
            const char* fmt = n.type == NT_POWER_UP ? tr(" · без света %02lu:%02lu") : tr(" · с запуска %02lu:%02lu");
            snprintf(meta + l, sizeof(meta) - l, fmt, (unsigned long)(n.dur / 3600), (unsigned long)(n.dur / 60 % 60));
        } else if (n.dur) {
            char d[32];
            fmtDur(n.dur, d, sizeof(d));
            size_t l = strlen(meta);
            snprintf(meta + l, sizeof(meta) - l, tr(" · длился %s"), d);
        }
        trimTo(meta, F_S, NTC_TEXT_W);
        txt(meta, NTC_TEXT_X, ry + 23, F_S, C_TEXT2, C_CARD, TL_DATUM);
        if (r + 1 < NTC_VISIBLE && idx + 1 < total)
            tft.drawFastHLine(NTC_LIST_X + 6, ry + NTC_ROW_H - 2, NTC_BLIST_RIGHT - NTC_LIST_X - 6, C_LINE);
    }
    if (maxScroll > 0) {
        int track = NTC_ROW_H * NTC_VISIBLE;
        int thumb = max(18, track * NTC_VISIBLE / total);
        int ty = NTC_LIST_Y + (track - thumb) * scroll / max(1, maxScroll);
        drawScrollbar(NTC_BAR_X, NTC_LIST_Y, track, 3, ty, thumb, C_CARD);
        txt("↑", NTC_BAR_X - 4, NTC_LIST_Y, F_S, scroll > 0 ? C_ACCENT : C_LINE, C_CARD, TR_DATUM);
        txt("↓", NTC_BAR_X - 4, NTC_LIST_Y + track - 22, F_S, scroll < maxScroll ? C_ACCENT : C_LINE, C_CARD, TR_DATUM);
    }
}

void drawNotifications(bool full) {
    if (full) {
        tft.fillScreen(C_BG);
        drawTitle("Уведомления");
        drawHeaderCount();
        drawHeaderState();
        drawButtons();
        lastVer = 0xFFFFFFFFu;
        lastLevel = NL_UNKNOWN;
    }
    uint32_t v = notifyVersion();
    NetLevel lv = inetStateNow().level;
    bool hdr = full || v != lastVer || lv != lastLevel;
    if (full || v != lastVer) {
        lastVer = v;
        drawButtons();
        drawList();
    }
    if (hdr) {
        lastLevel = lv;
        drawHeaderCount();
        drawHeaderState();
    }
}

void openNotifications() {
    open = true;
    scroll = 0;
    notifyMarkRead();
    drawCurrent(true);
}

void closeNotifications() {
    open = false;
    current = homeScreen();
    drawCurrent(true);
}

void notificationsForceClose() { open = false; }

bool notificationsOpen() { return open; }

void notificationsTouch(int x, int y) {
    if (y >= NTC_BTN_Y - 6 && y < NTC_BTN_Y + NTC_BTN_H + 6) {
        if (x >= NTC_CLOSE_X) return closeNotifications();
        if (x >= NTC_CLEAR_X && x < NTC_CLEAR_X + NTC_CLEAR_W) {
            notifyClear();
            scroll = 0;
            drawNotifications(true);
            return;
        }
        return;
    }
    if (notifyCount() <= NTC_VISIBLE) return;
    if (x < NTC_LIST_X - 4 || x >= NTC_BAR_X + 6 || y < NTC_LIST_Y - 4 || y >= NTC_LIST_Y + NTC_ROW_H * NTC_VISIBLE + 4) return;
    int maxScroll = (int)notifyCount() - NTC_VISIBLE;
    int step = NTC_VISIBLE - 1;
    scroll += (y < NTC_LIST_Y + NTC_ROW_H * NTC_VISIBLE / 2) ? -step : step;
    scroll = constrain(scroll, 0, maxScroll);
    drawList();
}

void drawBellButton() {
    bool unread = notifyUnread();
    int x = ClockActions::bellX(tmr.running);
    if (drawnAlready(x, NET_BTN_Y, hashMix(0xBE11u, unread ? 1u : 0u))) return;
    int w = ClockActions::bellW(tmr.running);
    tft.fillRect(x - 1, NET_BTN_Y - 1, w + 2, NET_BTN_H + 2, C_BG);
    panel(x, NET_BTN_Y, w, NET_BTN_H);
    int cx = x + w / 2, cy = NET_BTN_Y + NET_BTN_H / 2;
    drawBell(cx, cy, unread ? C_TEXT : C_DIM, C_CARD);
    if (unread) tft.fillSmoothCircle(cx + 10, cy - 10, 4, C_BAD, C_CARD);
}
