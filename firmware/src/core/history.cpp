#include "app/app.h"

History hist24;

bool fetchHistory() {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(hist24.err, "Нет Wi-Fi", sizeof(hist24.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS + 2000);
    http.useHTTP10(true);
    char path[64];
    snprintf(path, sizeof(path), "/api/v1/history?hours=24&points=%d&fields=t,p", HIST_POINTS);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) return false;
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(hist24.err, "Сервер недоступен", sizeof(hist24.err));
        else snprintf(hist24.err, sizeof(hist24.err), "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    if (e) {
        strlcpy(hist24.err, "Ошибка ответа сервера", sizeof(hist24.err));
        return false;
    }
    hist24.end = doc["end"] | 0UL;
    hist24.step = doc["step"] | 600UL;
    JsonArrayConst ta = doc["t"], pa = doc["p"];
    for (int i = 0; i < HIST_POINTS; i++) {
        JsonVariantConst tv = ta[i], pv = pa[i];
        hist24.t[i] = tv.isNull() ? NO_VAL : (int16_t)lroundf(tv.as<float>() * 10);
        hist24.p[i] = pv.isNull() ? NO_VAL : (int16_t)lroundf(pv.as<float>() * 10);
    }
    hist24.ok = true;
    hist24.fetchedAt = millis();
    hist24.err[0] = '\0';
    return true;
}

