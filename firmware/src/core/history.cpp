#include "app/app.h"
#include "app/history_request.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

History hist24;

bool fetchHistory() {
    const bool ok = requestHistory(HISTORY_DAY_HOURS, HISTORY_DAY_POINTS);
    if (ok) histRestoreFromServer();
    return ok;
}

bool historyMatches(int hours, int points) {
    return hist24.ok && hist24.hours == hours && hist24.points == points;
}

bool requestHistory(int hours, int points) {
    if (points < 2 || points > HIST_POINTS) return false;
    strlcpy(hist24.err, "Ошибка запроса", sizeof(hist24.err));
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(hist24.err, "Нет Wi-Fi", sizeof(hist24.err));
        return false;
    }
    if (!memAvailable(3072, MO_HISTORY)) {
        strlcpy(hist24.err, "Мало памяти", sizeof(hist24.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS + 2000);
    http.useHTTP10(true);
    char path[64];
    snprintf(path, sizeof(path), "/api/v1/history?hours=%d&points=%d&fields=t,p", hours, points);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        notifyAdd(NT_HISTORY);
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(hist24.err, "Сервер недоступен", sizeof(hist24.err));
        else snprintf(hist24.err, sizeof(hist24.err), tr("Ошибка сервера: HTTP %d"), code);
        http.end();
        notifyAdd(NT_HISTORY);
        return false;
    }
    JsonDocument filter;
    filter["t"][0] = true;
    filter["p"][0] = true;
    filter["end"] = true;
    filter["step"] = true;
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
    http.end();
    if (e) {
        strlcpy(hist24.err, "Ошибка ответа сервера", sizeof(hist24.err));
        notifyAdd(NT_HISTORY);
        return false;
    }
    JsonArrayConst ta = doc["t"], pa = doc["p"];
    uint32_t end = doc["end"] | 0UL, step = doc["step"] | 0UL;
    if (!end || ta.size() != size_t(points) || pa.size() != size_t(points) || !step) {
        strlcpy(hist24.err, "Неверные данные", sizeof(hist24.err));
        notifyAdd(NT_HISTORY);
        return false;
    }
    if (step != hours * 3600UL / points) {
        strlcpy(hist24.err, "Период недоступен", sizeof(hist24.err));
        return false;
    }
    hist24.end = end;
    hist24.step = step;
    hist24.hours = hours;
    hist24.points = points;
    for (int i = 0; i < points; i++) {
        JsonVariantConst tv = ta[i], pv = pa[i];
        hist24.t[i] = tv.isNull() ? NO_VAL : (int16_t)lroundf(tv.as<float>() * 10);
        hist24.p[i] = pv.isNull() ? NO_VAL : (int16_t)lroundf(pv.as<float>() * 10);
    }
    hist24.ok = true;
    hist24.fetchedAt = millis();
    hist24.err[0] = '\0';
    return true;
}

