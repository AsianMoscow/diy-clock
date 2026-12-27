#include "app/app.h"
#include "core/power.h"
#include "features/power_graph.h"

namespace PowerGraph {
namespace {
int tab, selected = -1;
uint32_t lastMinute, lastEvent, firstHour;
bool confirmReset;
uint32_t confirmAt;
constexpr int tabX = 180, pitch = 98;
constexpr int resetX = 372, resetY = 286, resetW = 92, resetH = 28;

void drawResetButton() {
    calButton(resetX, resetY, resetW, resetH, confirmReset ? "Точно?" : "Сброс",
              confirmReset ? C_BAD : C_BTN, confirmReset ? C_BG : C_TEXT, F_S);
}
constexpr int hours[] = {12, 24, 168};
constexpr const char* labels[] = {"12 ч", "24 ч", "Неделя"};

void duration(char* text, size_t size, uint32_t s, bool seconds = false) {
    if (seconds) snprintf(text, size, "%02u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
    else snprintf(text, size, "%02u:%02u", s / 3600, s / 60 % 60);
}

void statistic(int i, const char* title, const char* value, uint16_t color) {
    const int x = 12 + i * 154;
    panel(x, 216, 148, 62);
    txt(title, x + 74, 231, F_S, C_TEXT2, C_CARD, MC_DATUM);
    txt(value, x + 74, 259, F_M, color, C_CARD, MC_DATUM);
}

void summary(uint32_t now) {
    const bool detail = selected >= 0;
    const time_t start = firstHour + (detail ? selected * 3600 : 0);
    auto sum = PowerLog::range(start, start + (detail ? 1 : hours[tab]) * 3600, now);
    char text[36];
    tft.fillRect(25, 55, 430, 25, C_CARD);
    if (detail) {
        const tm t = *localtime(&start);
        snprintf(text, sizeof(text), "%02d.%02d   %02d:00 - %02d:00", t.tm_mday, t.tm_mon + 1,
                 t.tm_hour, (t.tm_hour + 1) % 24);
        txt(text, 26, 68, F_S, C_ACCENT, C_CARD, ML_DATUM);
        txt(sum.on + sum.off ? labels[tab] : "Нет данных", 454, 68, F_S, C_TEXT2, C_CARD, MR_DATUM);
    } else {
        const bool off = Power::onBattery();
        const uint16_t color = off ? C_BAD : C_GOOD;
        tft.fillSmoothCircle(33, 68, 5, color, C_CARD);
        txt(!lastEvent ? "Нет данных" : off ? "Света нет" : "Свет есть", 48, 68,
            F_S, color, C_CARD, ML_DATUM);
        if (lastEvent && now >= lastEvent) {
            duration(text, sizeof(text), now - lastEvent);
            txt(text, 454, 68, F_S, color, C_CARD, MR_DATUM);
        }
    }
    const bool data = sum.on || sum.off || sum.outages;
    duration(text, sizeof(text), sum.on, detail);
    statistic(0, "Со светом", data ? text : "--", C_GOOD);
    duration(text, sizeof(text), sum.off, detail);
    statistic(1, "Без света", data ? text : "--", C_BAD);
    snprintf(text, sizeof(text), "%u", sum.outages);
    statistic(2, "Отключений", data ? text : "--", C_TEXT);
}

void cell(int i, uint32_t now, const PowerLog::HourTotals* cached = nullptr) {
    const bool week = tab == 2;
    const int step = week ? 16 : 432 / hours[tab];
    const int x = week ? 72 + i % 24 * step : 24 + i * step;
    const int y = week ? 102 + i / 24 * 15 : 87;
    const int w = step - (week ? 2 : 4), h = week ? 12 : 91;
    const uint32_t at = firstHour + i * 3600;
    PowerLog::HourTotals local;
    if (cached) local = cached[i];
    else {
        const auto sum = PowerLog::range(at, at + 3600, now);
        local.on = sum.on;
        local.off = sum.off;
    }
    const uint32_t span = at >= now ? 1 : min(3600U, now - at);
    int red = local.off ? max(1, int((local.off * h + span / 2) / span)) : 0;
    int green = min(h - red, int((local.on * h + span / 2) / span));
    tft.fillRect(x, y, w, h, at > now ? C_BG : C_LINE);
    if (green) tft.fillRect(x, y + h - green, w, green, C_GOOD);
    if (red) tft.fillRect(x, y + h - green - red, w, red, C_BAD);
    tft.drawRect(x - 1, y - 1, w + 2, h + 2, i == selected ? C_TEXT : C_CARD);
}

void chart(uint32_t now, int hour) {
    const bool week = tab == 2;
    char text[16];
    panel(12, 52, 456, 158);
    if (week) {
        for (int h = 0; h < 24; h += 3) {
            snprintf(text, sizeof(text), "%02d", h);
            txt(text, 79 + h * 16, 90, F_S, C_TEXT2, C_CARD, MC_DATUM);
        }
        for (int d = 0; d < 7; ++d) {
            time_t stamp = firstHour + d * 86400;
            snprintf(text, sizeof(text), "%02d", localtime(&stamp)->tm_mday);
            txt(text, 41, 108 + d * 15, F_S, C_TEXT2, C_CARD, MC_DATUM);
        }
    } else {
        const int step = 432 / hours[tab];
        for (int i = 0; i < hours[tab]; i += tab ? 2 : 1) {
            snprintf(text, sizeof(text), "%02d", (hour + 25 - hours[tab] + i) % 24);
            txt(text, 22 + step / 2 + i * step, 193, F_S, C_TEXT2, C_CARD, MC_DATUM);
        }
    }
    // Неделя: 168 ячеек дешевле посчитать одним проходом; буфер освобождается сразу.
    const int n = hours[tab];
    PowerLog::HourTotals* sums = (PowerLog::HourTotals*)malloc(sizeof(PowerLog::HourTotals) * n);
    if (sums && PowerLog::hours(firstHour, n, now, sums)) {
        for (int i = 0; i < n; ++i) cell(i, now, sums);
    } else {
        for (int i = 0; i < n; ++i) cell(i, now);
    }
    free(sums);
}
}

void open() { selected = -1; }

bool resetHit(int x, int y) {
    return x >= resetX && x < resetX + resetW && y >= resetY && y < resetY + resetH;
}

int hit(int x, int y) {
    if (resetHit(x, y)) return 201;
    if (y >= 280) return 200;
    if (y < 50 && x >= tabX && x < tabX + 3 * pitch) return (x - tabX) / pitch;
    if (tab == 2) {
        if (x >= 72 && x < 456 && y >= 102 && y < 207)
            return 3 + (y - 102) / 15 * 24 + (x - 72) / 16;
    } else if (x >= 24 && x < 456 && y >= 80 && y < 210)
        return 3 + (x - 24) * hours[tab] / 432;
    return -1;
}

void draw(bool full) {
    if (confirmReset && millis() - confirmAt >= 3000) {
        confirmReset = false;
        if (!full) drawResetButton();
    }
    const time_t stamp = time(nullptr);
    const uint32_t now = stamp, event = PowerLog::since();
    if (!full && lastMinute == now / 60 && event == lastEvent) return;
    const bool newHour = lastMinute / 60 != now / 3600;
    const bool transition = event != lastEvent;
    lastMinute = now / 60;
    lastEvent = event;
    const tm t = *localtime(&stamp);
    const uint32_t start = now - t.tm_sec - t.tm_min * 60 -
        (tab == 2 ? 144 + t.tm_hour : hours[tab] - 1) * 3600;
    const bool moved = firstHour != start;
    if (moved) selected = -1;
    firstHour = start;
    if (full) {
        drawChrome();
        drawTitle("Питание");
        for (int i = 0; i < 3; ++i)
            calButton(tabX + i * pitch, 7, 92, 38, labels[i],
                      i == tab ? C_ACCENT : C_BTN, i == tab ? C_BG : C_TEXT, F_S);
        txt("← Назад", 16, 300, F_S, C_ACCENT, C_BG, ML_DATUM);
        tft.fillRoundRect(267, 294, 12, 12, 3, C_LINE);
        txt("Нет данных", 287, 300, F_S, C_TEXT2, C_BG, ML_DATUM);
        drawResetButton();
    }
    if (full || moved || newHour) chart(now, t.tm_hour);
    else {
        const int index = (now - start) / 3600;
        // Подтверждение A0 может прийти уже в следующем часу.
        if (transition && index && event < start + index * 3600) cell(index - 1, now);
        cell(index, now);
    }
    summary(now);
}

void tap(int x, int y) {
    const int key = hit(x, y);
    if (key == 201) {
        if (confirmReset && millis() - confirmAt < 3000) {
            PowerLog::clear();
            confirmReset = false;
            selected = -1;
            lastMinute = lastEvent = firstHour = 0;
            draw(true);
        } else {
            confirmReset = true;
            confirmAt = millis();
            drawResetButton();
        }
        return;
    }
    if (confirmReset) {
        confirmReset = false;
        drawResetButton();
    }
    if (key >= 0 && key < 3) {
        tab = key;
        selected = -1;
        return draw(true);
    }
    const uint32_t now = time(nullptr);
    const int old = selected;
    selected = key >= 3 && key != 200 && key - 3 != old ? key - 3 : -1;
    if (old >= 0) cell(old, now);
    if (selected >= 0) cell(selected, now);
    summary(now);
}
}
