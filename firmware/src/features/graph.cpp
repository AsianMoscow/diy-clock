#include "app/app.h"
#include "app/home_graph.h"
#include "app/history_request.h"

namespace HomeGraph {
namespace {
struct Period {
    const char* label;
    int hours, points;
    const char* step;
};
constexpr Period periods[] = {
    {"День", HISTORY_DAY_HOURS, HISTORY_DAY_POINTS, "Шаг 30 мин"},
    {"Неделя", 168, 84, "Шаг 2 ч"},
    {"Месяц", 720, 120, "Шаг 6 ч"}
};
int selected = 0;
unsigned long attempted = 0;
bool available = false;

void footer(const char* status, uint16_t color) {
    tft.fillRect(0, 280, W, 40, C_BG);
    txt("← Назад", 18, 300, F_S, C_ACCENT, C_BG, ML_DATUM);
    txt(status, 462, 300, F_S, color, C_BG, MR_DATUM);
}

void axis(int y, int count) {
    // Метки стоят в центре соответствующих интервалов, включая крайние.
    for (int k = 0; k <= 4; ++k) {
        int i = (count - 1) * k / 4;
        int x = 26 + i * 428 / (count - 1);
        time_t stamp = hist24.end - (count - i) * hist24.step + hist24.step / 2;
        char label[12];
        strftime(label, sizeof(label), selected ? "%d.%m" : "%H:%M", localtime(&stamp));
        for (int row = y + 39; row <= y + 80; row += 5)
            tft.drawFastVLine(x, row, 2, C_LINE);
        txt(label, constrain(x, 54, 426), y + 95, F_S, C_TEXT2, C_CARD, MC_DATUM);
    }
}

void card(int y, bool pressure, const char* message) {
    panel(12, y, 456, 111);
    const uint16_t color = pressure ? C_ACCENT : C_OBS;
    const int decimals = pressure ? 0 : 1;
    txt(pressure ? "Давление" : "Температура", 26, y + 19, F_S, C_TEXT, C_CARD, ML_DATUM);
    const int16_t* values = pressure ? hist24.p : hist24.t;
    int count = available ? periods[selected].points : 0;
    int low = INT16_MAX, high = INT16_MIN, last = -1;
    for (int i = 0; i < count; ++i) {
        if (values[i] == NO_VAL) continue;
        low = min(low, int(values[i]));
        high = max(high, int(values[i]));
        last = i;
    }
    char a[16], b[16], text[64];
    bool live = pressure ? baro.present && baro.ok : indoorFresh();
    if (live) {
        fmtNum(a, sizeof(a), pressure ? baro.hpa * 0.750062f : indoor.t, decimals);
        snprintf(text, sizeof(text), "%s %s", a, tr(pressure ? "мм" : "°C"));
    } else strlcpy(text, "—", sizeof(text));
    useFont(F_M);
    int right = 455 - tft.textWidth(text) - 8;
    txt(text, 455, y + 19, F_M, color, C_CARD, MR_DATUM);
    if (last < 0) {
        txt(message ? message : "Нет данных за период", CX, y + 66, F_S,
            C_TEXT2, C_CARD, MC_DATUM);
        return;
    }
    fmtNum(a, sizeof(a), low / 10.0, decimals);
    fmtNum(b, sizeof(b), high / 10.0, decimals);
    snprintf(text, sizeof(text), tr("мин %s · макс %s"), a, b);
    useFont(F_S);
    if (tft.textWidth(text) > right - 160)
        snprintf(text, sizeof(text), "%s … %s", a, b);
    txt(text, (160 + right) / 2, y + 19, F_S, C_TEXT2, C_CARD, MC_DATUM);

    axis(y, count);
    int span = max(high - low, pressure ? 40 : 20);
    auto X = [count](int i) { return 26 + i * 428 / (count - 1); };
    auto Y = [&](int v) { return y + 59 - (2 * v - high - low) * 19 / span; };
    const uint16_t fill = lerp565(C_CARD, color, 42);
    for (int i = 0; i < count; ++i) {
        if (values[i] == NO_VAL) continue;
        int x = X(i), z = Y(values[i]);
        if (i + 1 == count || values[i + 1] == NO_VAL) {
            if (!i || values[i - 1] == NO_VAL || i == last)
                tft.fillSmoothCircle(x, z, i == last ? 4 : 2, color, C_CARD);
            continue;
        }
        int next = X(i + 1), end = Y(values[i + 1]);
        for (int col = x; col < next; ++col) {
            int top = z + (end - z) * (col - x) / (next - x);
            tft.drawFastVLine(col, top, y + 81 - top, fill);
        }
        tft.drawWideLine(x, z, next, end, 2.5, color, C_CARD);
    }
}
}

void open() {
    selected = 0;
    available = false;
}

bool tap(int x, int y) {
    int key = hit(x, y);
    if (key == 3) return false;
    if (key >= 0 && (selected != key || hist24.err[0])) {
        selected = key;
        drawGraph(true);
    }
    return true;
}

void render(bool full) {
    const Period& period = periods[selected];
    if (!full && millis() - attempted < HISTORY_REFRESH_MS) return;
    const bool fresh = historyMatches(period.hours, period.points) && hist24.fetchedAt &&
                       millis() - hist24.fetchedAt < HISTORY_REFRESH_MS;
    if (full) {
        drawChrome();
        drawTitle("Дома");
        for (int i = 0; i < 3; ++i)
            calButton(tabX + i * pitch, 7, 106, 38, periods[i].label,
                      selected == i ? C_ACCENT : C_BTN, selected == i ? C_BG : C_TEXT, F_S);
        if (!fresh) {
            card(52, false, "Загрузка…");
            card(168, true, "Загрузка…");
        }
    }
    bool ok = fresh;
    if (fresh) attempted = hist24.fetchedAt;
    else {
        footer("Загрузка…", C_TEXT2);
        ok = period.hours == HISTORY_DAY_HOURS && period.points == HISTORY_DAY_POINTS
                 ? fetchHistory()
                 : requestHistory(period.hours, period.points);
        attempted = millis();
    }
    const bool matches = historyMatches(period.hours, period.points);
    available = matches;
    const char* message = matches ? nullptr : "Коснитесь вкладки для повтора";
    card(52, false, message);
    card(168, true, message);
    footer(ok ? period.step : matches ? "Данные устарели" : hist24.err,
           ok ? C_TEXT2 : C_BAD);
}
}

void drawGraph(bool full) {
    HomeGraph::render(full);
}
