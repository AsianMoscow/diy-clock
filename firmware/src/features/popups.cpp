#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

bool weekReady = false;

WeekDay weekDays[7];

ForecastData fcd;

PopKind pop = POP_NONE;

int16_t jInt(JsonVariantConst v) { return v.isNull() ? NO_VAL : (int16_t)(v.as<int>()); }

float jFloat(JsonVariantConst v) { return v.isNull() ? -1 : v.as<float>(); }

bool fetchForecast() {
    fcd.ok = false;
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(fcd.err, "Нет Wi-Fi", sizeof(fcd.err));
        return false;
    }
    if (!memAvailable(4096, MO_FORECAST)) {
        strlcpy(fcd.err, "Мало памяти", sizeof(fcd.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/forecast")) {
        strlcpy(fcd.err, "Неверный адрес", sizeof(fcd.err));
        notifyAdd(NT_FORECAST);
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code == 404) strlcpy(fcd.err, "Обновите сервер", sizeof(fcd.err));
        else if (code < 0) strlcpy(fcd.err, "Сервер недоступен", sizeof(fcd.err));
        else snprintf(fcd.err, sizeof(fcd.err), tr("Ошибка сервера: HTTP %d"), code);
        http.end();
        notifyAdd(NT_FORECAST);
        return false;
    }
    JsonDocument filter;
    for (const char* k : {"temp", "feels", "hum", "tmax", "tmin", "pop", "press",
                          "wind", "gust", "uv", "psum", "daylen", "icon", "desc",
                          "wdir", "rise", "set"})
        filter["data"][k] = true;
    for (const char* k : {"h", "t", "p", "i"})
        filter["data"]["hours"][0][k] = true;
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
    http.end();
    JsonVariantConst d = doc["data"];
    if (e || d.isNull()) {
        strlcpy(fcd.err, e ? "Ошибка ответа сервера" : "Прогноза пока нет", sizeof(fcd.err));
        notifyAdd(NT_FORECAST);
        return false;
    }
    fcd.temp = jInt(d["temp"]);
    fcd.feels = jInt(d["feels"]);
    fcd.hum = jInt(d["hum"]);
    fcd.tmax = jInt(d["tmax"]);
    fcd.tmin = jInt(d["tmin"]);
    fcd.pop = jInt(d["pop"]);
    fcd.press = jInt(d["press"]);
    fcd.wind = jFloat(d["wind"]);
    fcd.gust = jFloat(d["gust"]);
    fcd.uv = jFloat(d["uv"]);
    fcd.psum = jFloat(d["psum"]);
    fcd.daylen = d["daylen"] | 0L;
    fcd.icon = parseIcon(d["icon"] | "");
    strlcpy(fcd.desc, d["desc"] | "", sizeof(fcd.desc));
    strlcpy(fcd.wdir, d["wdir"] | "", sizeof(fcd.wdir));
    strlcpy(fcd.rise, d["rise"] | "", sizeof(fcd.rise));
    strlcpy(fcd.set, d["set"] | "", sizeof(fcd.set));
    fcd.nh = 0;
    for (JsonVariantConst h : d["hours"].as<JsonArrayConst>()) {
        if (fcd.nh >= 8) break;
        ForecastHour& o = fcd.hours[fcd.nh++];
        strlcpy(o.h, h["h"] | "", sizeof(o.h));
        o.t = jInt(h["t"]);
        o.p = jInt(h["p"]);
        o.i = parseIcon(h["i"] | "");
    }
    fcd.err[0] = '\0';
    fcd.ok = true;
    return true;
}

void fmtTemp(char* out, size_t n, int16_t t) {
    if (t == NO_VAL) strlcpy(out, "—", n);
    else snprintf(out, n, "%s%d°", t > 0 ? "+" : (t < 0 ? "−" : ""), abs(t));
}

void weatherMetric(int x, int y, uint8_t icon, const char* value, const char* note) {
    panel(x, y, 126, 72);
    drawWeatherIcon(x + 24, y + 25, icon, false, C_CARD);
    useFont(F_M);
    bool compact = tft.textWidth(value) > 72;
    txt(value, x + 81, y + (compact ? 12 : 7), compact ? F_S : F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(note, x + 63, y + 44, F_S, C_TEXT2, C_CARD, TC_DATUM);
}

void drawWeatherPopup() {
    tft.fillScreen(C_BG);
    if (!fcd.ok) {
        panel(12, 72, 456, 176);
        drawWeatherIcon(CX, 110, fcd.err[0] ? W_UNKNOWN : W_CLOUD, false, C_CARD);
        txt("Прогноз погоды", CX, 138, F_T, C_TEXT, C_CARD, TC_DATUM);
        txt(fcd.err[0] ? fcd.err : "Загружаю…", CX, 194, F_S, fcd.err[0] ? C_WARN : C_TEXT2, C_CARD, TC_DATUM);
        return;
    }
    panel(12, 8, 188, 152);
    drawWeatherIcon(46, 37, fcd.icon, false, C_CARD);
    char b[64], t[16], u[16];
    fmtTemp(t, sizeof(t), fcd.temp);
    txt(t, 78, 16, F_T, C_TEXT, C_CARD);
    useFont(F_S);
    const char* fdesc = tr(fcd.desc);
    const char* desc = fdesc[0] && tft.textWidth(fdesc) <= 168 ? fdesc : weatherText(fcd.icon);
    txt(desc, 106, 58, F_S, C_ACCENT, C_CARD, TC_DATUM);
    fmtTemp(t, sizeof(t), fcd.feels);
    snprintf(b, sizeof(b), tr("Ощущается %s"), t);
    txt(b, 106, 83, F_S, C_TEXT2, C_CARD, TC_DATUM);
    tft.drawFastHLine(24, 111, 164, C_LINE);
    fmtTemp(t, sizeof(t), fcd.tmin);
    fmtTemp(u, sizeof(u), fcd.tmax);
    snprintf(b, sizeof(b), "↓ %s   ↑ %s", t, u);
    txt(b, 106, 122, F_S, C_TEXT, C_CARD, TC_DATUM);

    strlcpy(t, "—", sizeof(t));
    if (fcd.wind >= 0) fmtNum(t, sizeof(t), fcd.wind, 1);
    snprintf(b, sizeof(b), tr("%s м/с"), t);
    char gust[32];
    strlcpy(gust, fcd.wdir, sizeof(gust));
    if (fcd.gust >= 0) {
        fmtNum(u, sizeof(u), fcd.gust, 0);
        snprintf(gust, sizeof(gust), tr("%s ↑ %s м/с"), fcd.wdir, u);
    }
    weatherMetric(208, 8, SKY_WIND, b, gust);
    strlcpy(t, "—", sizeof(t));
    if (fcd.hum != NO_VAL) snprintf(t, sizeof(t), "%d%%", fcd.hum);
    weatherMetric(342, 8, SKY_HUM, t, "Влажность");
    strlcpy(t, "—", sizeof(t));
    if (fcd.press != NO_VAL) snprintf(t, sizeof(t), "%d", fcd.press);
    weatherMetric(208, 88, SKY_PRESS, t, "мм рт. ст.");
    strlcpy(t, "—", sizeof(t));
    if (fcd.pop != NO_VAL) snprintf(t, sizeof(t), "%d%%", fcd.pop);
    strlcpy(b, "Осадки", sizeof(b));
    if (fcd.psum >= 0) {
        fmtNum(u, sizeof(u), fcd.psum, 1);
        snprintf(b, sizeof(b), tr("%s мм"), u);
    }
    weatherMetric(342, 88, W_RAIN, t, b);

    panel(12, 168, 456, 110);
    if (!fcd.nh) txt("Нет почасового прогноза", CX, 211, F_S, C_DIM, C_CARD, TC_DATUM);
    for (int i = 0; i < fcd.nh; ++i) {
        const ForecastHour& h = fcd.hours[i];
        int cx = CX + (2 * i + 1 - fcd.nh) * 28;
        txt(h.h, cx, 172, F_S, C_TEXT2, C_CARD, TC_DATUM);
        drawWeatherIcon(cx, 212, h.i, false, C_CARD);
        fmtTemp(t, sizeof(t), h.t);
        txt(t, cx, 230, F_S, C_TEXT, C_CARD, TC_DATUM);
        if (h.p != NO_VAL) {
            snprintf(t, sizeof(t), "%d%%", h.p);
            txt(t, cx, 252, F_S, h.p >= 10 ? C_ACCENT : C_DIM, C_CARD, TC_DATUM);
        }
    }
    drawSunEvent(14, 288, true, C_WARN, C_BG);
    drawSunEvent(108, 288, false, C_OBS, C_BG);
    txt(fcd.rise[0] ? fcd.rise : "—", 44, 288, F_S, C_TEXT, C_BG);
    txt(fcd.set[0] ? fcd.set : "—", 138, 288, F_S, C_TEXT, C_BG);
    if (fcd.daylen > 0) {
        snprintf(b, sizeof(b), tr("День %ld ч %02ld мин"), fcd.daylen / 3600, fcd.daylen % 3600 / 60);
        txt(b, 210, 288, F_S, C_TEXT2, C_BG);
    }
    if (fcd.uv >= 0) {
        fmtNum(t, sizeof(t), fcd.uv, 1);
        snprintf(b, sizeof(b), tr("УФ %s"), t);
        txt(b, 466, 288, F_S, C_WARN, C_BG, TR_DATUM);
    }
}

bool fetchWeek() {
    if (WiFi.status() != WL_CONNECTED) return false;
    if (!memAvailable(4096, MO_WEEK)) return false;
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, WEEK_PORT, "/api/v1/week")) {
        notifyAdd(NT_WEEK);
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    JsonDocument filter;
    for (const char* k : {"date", "n", "t", "i"}) filter["days"][0][k] = true;
    JsonDocument doc;
    bool ok = http.GET() == HTTP_CODE_OK &&
              !deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    JsonArrayConst rows = doc["days"].as<JsonArrayConst>();
    if (!ok || rows.size() != 7) {
        notifyAdd(NT_WEEK);
        return false;
    }
    int i = 0;
    for (JsonVariantConst row : rows) {
        WeekDay& day = weekDays[i++];
        const char* date = row["date"] | "";
        if (strlen(date) != 10) return false;
        snprintf(day.label, sizeof(day.label), "%.2s.%.2s", date + 8, date + 5);
        day.count = row["n"] | -1;
        if (day.count < 0 || day.count > 99999) day.count = -1;
        day.temp = jInt(row["t"]);
        day.icon = parseIcon(row["i"] | "");
    }
    return true;
}

void drawWeek(bool loading) {
    tft.fillScreen(C_BG);
    calButton(10, 7, 42, 38, "◀", C_BTN, C_TEXT);
    txt("Личный состав", 64, 5, F_T, C_TEXT);
    txt("Все направления", 464, 14, F_S, C_TEXT2, C_BG, TR_DATUM);
    if (loading || !weekReady) {
        txt(loading ? "Загружаю…" : "Сводка недоступна", CX, 142, F_M, C_TEXT2, C_BG, TC_DATUM);
        return;
    }
    int total = 0, peak = 1, known = 0;
    for (const WeekDay& d : weekDays) {
        if (d.count < 0) continue;
        total += d.count;
        if (d.count > peak) peak = d.count;
        ++known;
    }
    char b[48], n[20];
    panel(12, 52, 456, 228);
    if (known == 7) {
        fmtNum(n, sizeof(n), total, 0);
        snprintf(b, sizeof(b), tr("За неделю  %s"), n);
        txt(b, 28, 60, F_S, C_TEXT, C_CARD);
        fmtNum(n, sizeof(n), (total + 3) / 7, 0);
        snprintf(b, sizeof(b), tr("В среднем  %s"), n);
        txt(b, 452, 60, F_S, C_TEXT, C_CARD, TR_DATUM);
    } else {
        snprintf(b, sizeof(b), tr("Данные за %d из 7 дней"), known);
        txt(b, CX, 60, F_S, C_WARN, C_CARD, TC_DATUM);
    }
    tft.drawFastHLine(24, 187, 432, C_LINE);
    for (int i = 0; i < 7; ++i) {
        const WeekDay& d = weekDays[i];
        int x = 48 + 64 * i;
        int h = d.count > 0 ? 2 + 72 * d.count / peak : 0;
        if (h) tft.fillRoundRect(x - 16, 187 - h, 32, h, min(7, h / 2), C_ACCENT);
        if (d.count < 0) strlcpy(b, "—", sizeof(b));
        else snprintf(b, sizeof(b), "%ld", (long)d.count);
        txt(b, x, 161 - h, F_S, C_TEXT, C_CARD, TC_DATUM);
        txt(d.label, x, 190, F_S, C_TEXT2, C_CARD, TC_DATUM);
        if (d.icon != W_UNKNOWN) drawWeatherIcon(x, 232, d.icon, false, C_CARD);
        fmtTemp(b, sizeof(b), d.temp);
        txt(b, x, 251, F_S, C_TEXT, C_CARD, TC_DATUM);
    }
    txt("Погода · Донецкая область", CX, 288, F_S, C_TEXT2, C_BG, TC_DATUM);
}

void drawPopup() {
    if (pop == POP_WEEK) return drawWeek(false);
    else if (pop == POP_WEATHER) drawWeatherPopup();
}

void openPopup(PopKind k) {
    pop = k;
    if (k == POP_WEEK) {
        drawWeek(true);
        weekReady = fetchWeek();
    }
    if (k == POP_WEATHER) {
        fcd.ok = false;
        fcd.err[0] = '\0';
        drawWeatherPopup();                 // рамка и «Загружаю…», пока идёт запрос
        fetchForecast();
    }
    drawCurrent(true);
}

void closePopup() {
    pop = POP_NONE;
    current = homeScreen();
    drawCurrent(true);
}

