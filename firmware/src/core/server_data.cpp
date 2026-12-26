#include "app/app.h"
#include "core/diagnostics.h"
#include "core/link_health.h"

NetLevel parseNetLevel(const char* s) {
    if (!s) return NL_UNKNOWN;
    if (!strcmp(s, "ok")) return NL_OK;
    if (!strcmp(s, "partial")) return NL_PARTIAL;
    if (!strcmp(s, "down")) return NL_DOWN;
    return NL_UNKNOWN;
}

bool readSection(JsonVariantConst v, Section& s) {
    s.ok = v["ok"] | false;
    s.age = v["age"].isNull() ? -1L : v["age"].as<long>();
    if (v["data"].isNull()) {
        s.ok = false;
        return false;
    }
    s.has = true;
    s.at = timeValid() ? (uint32_t)(time(nullptr) - (s.age > 0 ? s.age : 0)) : 0;
    return true;
}

void readQuote(JsonVariantConst v, Quote& q) {
    q.has = !v.isNull();
    if (!q.has) return;
    q.val = v["val"] | 0.0f;
    q.chg = v["chg"] | 0.0f;
    q.pct = v["pct"] | 0.0f;
}

void readLoss(JsonVariantConst v, Loss& l) {
    l.total = v["total"] | 0L;
    l.inc = v["inc"] | 0L;
}

WeatherIcon parseIcon(const char* s) {
    if (!s) return W_UNKNOWN;
    if (!strcmp(s, "sun")) return W_SUN;
    if (!strcmp(s, "moon")) return W_MOON;
    if (!strcmp(s, "fog")) return W_FOG;
    if (!strcmp(s, "cloud")) return W_CLOUD;
    if (!strcmp(s, "rain")) return W_RAIN;
    if (!strcmp(s, "snow")) return W_SNOW;
    if (!strcmp(s, "storm")) return W_STORM;
    return W_UNKNOWN;
}

bool fetchData() {
    DiagScope diag("FW-03", "fetch");
    diagSample("сеть: старт");
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(linkErr, "Нет Wi-Fi", sizeof(linkErr));
        linkHealthReport(false, LF_WIFI);
        return false;
    }
    if (!memAvailable(2560)) {
        strlcpy(linkErr, "Мало памяти", sizeof(linkErr));
        diagSample("сеть: память");
        linkHealthReport(false, LF_MEMORY);
        return false;
    }

    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);  // без chunked — парсим прямо из потока

    if (!http.begin(client, SERVER_HOST, SERVER_PORT, API_PATH)) {
        strlcpy(linkErr, "Неверный адрес", sizeof(linkErr));
        linkHealthReport(false, LF_SERVER);
        return false;
    }

    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    diagPoint("FW-03", "http-response");
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(linkErr, "Сервер недоступен", sizeof(linkErr));
        else snprintf(linkErr, sizeof(linkErr), "HTTP %d", code);
        http.end();
        diagSample("сеть: ошибка");
        linkHealthReport(false, code < 0 ? LF_SERVER : LF_HTTP);
        return false;
    }

    // Ответ /clock компактный (~1,4 КБ); разбираем его целиком без отдельного фильтра,
    // чтобы не тратить heap на дерево фильтра и не фрагментировать его.
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, http.getStream());
    diagPoint("FW-03", "json-parsed");
    http.end();
    if (err) {
        snprintf(linkErr, sizeof(linkErr), "Ошибка JSON: %s", err.c_str());
        diagSample("сеть: JSON");
        linkHealthReport(false, LF_JSON);
        return false;
    }

    JsonVariantConst b = doc["balance"];
    if (readSection(b, M.balanceS)) {
        M.balance = b["data"]["val"] | 0.0f;
        M.low = b["data"]["low"] | false;
    }

    JsonVariantConst w = doc["weather"];
    if (readSection(w, M.weatherS)) {
        M.temp = w["data"]["temp"] | 0;
        M.icon = parseIcon(w["data"]["icon"] | "");
        strlcpy(M.desc, w["data"]["desc"] | "", sizeof(M.desc));
        strlcpy(M.rise, w["data"]["rise"] | "", sizeof(M.rise));   // восход и закат сегодня, «06:58»
        strlcpy(M.set, w["data"]["set"] | "", sizeof(M.set));
    }

    JsonVariantConst r = doc["rates"];
    if (readSection(r, M.ratesS)) {
        readQuote(r["data"]["usd"], M.usd);
        readQuote(r["data"]["eur"], M.eur);
        readQuote(r["data"]["cny"], M.cny);
        readQuote(r["data"]["eur_usd"], M.eurUsd);
        readQuote(r["data"]["usd_cny"], M.usdCny);
    }

    JsonVariantConst c = doc["commodities"];
    if (readSection(c, M.commS)) {
        readQuote(c["data"]["brent"], M.brent);
        readQuote(c["data"]["wti"], M.wti);
        readQuote(c["data"]["gas"], M.gas);
        readQuote(c["data"]["heating"], M.heating);
    }

    JsonVariantConst k = doc["crypto"];
    if (readSection(k, M.cryptoS)) {
        readQuote(k["data"]["btc"], M.btc);
        readQuote(k["data"]["eth"], M.eth);
        readQuote(k["data"]["sol"], M.sol);
        readQuote(k["data"]["ton"], M.ton);
    }

    JsonVariantConst l = doc["losses"];
    if (readSection(l, M.lossesS)) {
        M.day = l["data"]["day"] | 0L;
        readLoss(l["data"]["personnel"], M.personnel);
        readLoss(l["data"]["tanks"], M.tanks);
        readLoss(l["data"]["apv"], M.apv);
        readLoss(l["data"]["artillery"], M.artillery);
        readLoss(l["data"]["uav"], M.uav);
        saveLossCache();                        // копия на флеше — переживёт перезагрузку часов
    }

    JsonVariantConst n = doc["net"];
    netSum.level = parseNetLevel(n["state"] | "");
    netSum.ok = n["ok"] | 0;
    netSum.total = n["total"] | 0;

    linkErr[0] = '\0';
    diagSample("сеть: готово");
    linkHealthReport(true, LF_NONE);
    return true;
}

