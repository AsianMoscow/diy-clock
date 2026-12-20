// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <DHTesp.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <stddef.h>
#include <time.h>
#include <qrcode.h>
#include <EEPROM.h>

#include "config.h"
#include "fonts/font_s.h"
#include "fonts/font_m.h"
#include "fonts/font_t.h"
#include "build_info.h"   // генерируется tools/version.py
#include "holidays.h"

// Разметка рассчитана на 480x320 (setRotation(1))
constexpr int W = 480;
constexpr int H = 320;
constexpr int CX = W / 2;

TFT_eSPI tft = TFT_eSPI();
DHTesp dht;
#if BMP_USE_SPI
Adafruit_BMP280 bmp(BMP_CS_PIN);   // аппаратный SPI, общий с дисплеем
#else
Adafruit_BMP280 bmp;               // I2C
#endif
uint16_t touchCal[5] = TOUCH_CALIBRATION;

// =====================================================================
//  Модель данных
// =====================================================================
struct Section {
    bool ok = false;   // последняя попытка сервера обновить источник удалась
    long age = -1;     // возраст данных на сервере в момент запроса, сек
    bool has = false;  // данные вообще есть
    uint32_t at = 0;   // когда данные были свежими (unix), по нему считается возраст
};

struct Quote {
    bool has = false;
    float val = 0, chg = 0, pct = 0;
};

struct Loss {
    long total = 0, inc = 0;
};

enum WeatherIcon : uint8_t { W_UNKNOWN, W_SUN, W_MOON, W_CLOUD, W_FOG, W_RAIN, W_SNOW, W_STORM };

struct Model {
    Section balanceS;  float balance = 0; bool low = false;
    Section weatherS;  int temp = 0; WeatherIcon icon = W_UNKNOWN; char desc[48] = ""; char rise[6] = "", set[6] = "";
    Section ratesS;    Quote usd, eur, cny, eurUsd, usdCny;
    Section commS;     Quote brent, wti, gas, heating;
    Section cryptoS;   Quote btc, eth, sol, ton;
    Section lossesS;   long day = 0; Loss personnel, tanks, apv, artillery, uav;
} M;

// Internet checker: итог, который сервер присылает вместе с остальными данными
enum NetLevel : uint8_t { NL_UNKNOWN, NL_OK, NL_PARTIAL, NL_DOWN };
struct NetSummary {
    NetLevel level = NL_UNKNOWN;
    uint8_t ok = 0, total = 0;
} netSum;

static NetLevel parseNetLevel(const char* s) {
    if (!s) return NL_UNKNOWN;
    if (!strcmp(s, "ok")) return NL_OK;
    if (!strcmp(s, "partial")) return NL_PARTIAL;
    if (!strcmp(s, "down")) return NL_DOWN;
    return NL_UNKNOWN;
}

struct Indoor {
    bool everOk = false;
    bool lastOk = false;
    float t = 0, h = 0;
    unsigned long at = 0;     // millis() последнего удачного чтения
    uint32_t version = 0;
} indoor;

// --- Состояние связи ---
bool linkOk = false;
char linkErr[48] = "Запуск";
unsigned long lastSuccess = 0;
unsigned long lastFetchAttempt = 0;
unsigned long nextFetchDelay = 0;
uint32_t dataVersion = 0;
bool otaStarted = false;
bool otaActive = false;       // идёт прошивка по Wi-Fi — ничего лишнего не делаем

// Обслуживание фоном: OTA и стек Wi-Fi. Вызывается везде, где код чего-то ждёт, —
// вместо delay(), чтобы прошивка по Wi-Fi начиналась с первого раза.
void service() {
    if (otaStarted) ArduinoOTA.handle();
    yield();
}

// Подождать ms, не блокируя OTA и Wi-Fi (замена delay)
void pause(unsigned long ms) {
    unsigned long t0 = millis();
    while (millis() - t0 < ms) service();
}

bool timeValid();

long ageNow(const Section& s) {
    if (!s.has || !s.at || !timeValid()) return -1;
    long a = (long)(time(nullptr) - (time_t)s.at);
    return a < 0 ? 0 : a;
}

bool isStale(const Section& s, long limitSec) {
    long a = ageNow(s);
    return !s.has || !s.ok || a < 0 || a > limitSec;
}

bool indoorFresh() {
    return indoor.lastOk && millis() - indoor.at < STALE_INDOOR_MS;
}

// =====================================================================
//  Сеть
// =====================================================================
// true — в ответе есть данные раздела (их надо разобрать). Если сервер прислал раздел
// без данных (только что перезапущен, источник недоступен), прежние значения на часах
// остаются — с честным возрастом и пометкой «устарели», а не пропадают.
void saveLossCache();

static bool readSection(JsonVariantConst v, Section& s) {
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

static void readQuote(JsonVariantConst v, Quote& q) {
    q.has = !v.isNull();
    if (!q.has) return;
    q.val = v["val"] | 0.0f;
    q.chg = v["chg"] | 0.0f;
    q.pct = v["pct"] | 0.0f;
}

static void readLoss(JsonVariantConst v, Loss& l) {
    l.total = v["total"] | 0L;
    l.inc = v["inc"] | 0L;
}

static WeatherIcon parseIcon(const char* s) {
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
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(linkErr, "Нет Wi-Fi", sizeof(linkErr));
        return false;
    }

    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);  // без chunked — парсим прямо из потока

    if (!http.begin(client, SERVER_HOST, SERVER_PORT, API_PATH)) {
        strlcpy(linkErr, "Неверный адрес", sizeof(linkErr));
        return false;
    }

    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(linkErr, "Сервер недоступен", sizeof(linkErr));
        else snprintf(linkErr, sizeof(linkErr), "HTTP %d", code);
        http.end();
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, http.getStream());
    http.end();
    if (err) {
        snprintf(linkErr, sizeof(linkErr), "Ошибка JSON: %s", err.c_str());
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
    return true;
}

// =====================================================================
//  Барометр BMP280 и история давления
// =====================================================================
struct Baro {
    bool present = false;   // датчик найден при старте
    bool ok = false;        // последнее чтение удачное
    float hpa = 0;          // давление на месте установки, гПа
    uint32_t version = 0;
} baro;

// История в RTC-памяти ESP8266: переживает перезагрузку и OTA, но не отключение питания.
// Первые 32 блока RTC-памяти занимает загрузчик OTA, поэтому пишем с блока 32.
constexpr int HIST_N = 25;                 // 4 часа с шагом 10 минут
constexpr uint32_t HIST_MAGIC = 0xBA20C10C;
constexpr uint32_t RTC_OFFSET = 32;

struct PressureHistory {
    uint32_t magic;
    uint32_t lastEpoch;     // время последнего отсчёта
    uint16_t count;
    uint16_t head;          // индекс последнего отсчёта
    uint16_t v[HIST_N];     // (гПа - 800) * 50
    uint32_t crc;
} hist;

uint32_t histCrc() {
    const uint8_t* p = (const uint8_t*)&hist;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(PressureHistory, crc); i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

void histLoad() {
    ESP.rtcUserMemoryRead(RTC_OFFSET, (uint32_t*)&hist, sizeof(hist));
    if (hist.magic != HIST_MAGIC || hist.crc != histCrc() || hist.count > HIST_N || hist.head >= HIST_N) {
        memset(&hist, 0, sizeof(hist));
        hist.magic = HIST_MAGIC;
    }
}

void histSave() {
    hist.crc = histCrc();
    ESP.rtcUserMemoryWrite(RTC_OFFSET, (uint32_t*)&hist, sizeof(hist));
}

void histPush(float hpa, uint32_t epoch) {
    // перерыв больше трёх шагов (часы были выключены) — начинаем историю заново
    if (hist.count && epoch - hist.lastEpoch > 3 * PRESSURE_SAMPLE_SEC) hist.count = 0;
    hist.head = hist.count ? (hist.head + 1) % HIST_N : 0;
    float enc = (hpa - 800) * 50;
    hist.v[hist.head] = (uint16_t)constrain(enc, 0.0f, 65535.0f);
    if (hist.count < HIST_N) hist.count++;
    hist.lastEpoch = epoch;
    histSave();
}

float histAt(int back) {
    return hist.v[(hist.head - back + HIST_N) % HIST_N] / 50.0f + 800;
}

// Изменение давления за 3 часа, гПа. Пока истории меньше часа — false.
bool pressureTrend(float& d3h) {
    if (hist.count < 2) return false;
    const int steps3h = 3 * 3600 / PRESSURE_SAMPLE_SEC;
    int span = min((int)hist.count - 1, steps3h);
    if ((uint32_t)span * PRESSURE_SAMPLE_SEC < 3600) return false;
    d3h = (histAt(0) - histAt(span)) * steps3h / span;
    return true;
}

void baroBegin() {
#if !BMP_USE_SPI
    Wire.begin(BMP_SDA_PIN, BMP_SCL_PIN);
#endif
    // BMP280 (id 0x58); подойдёт и BME280 (id 0x60), регистры давления у них одинаковые
    baro.present = bmp.begin(BMP280_ADDRESS_ALT, BMP280_CHIPID) || bmp.begin(BMP280_ADDRESS_ALT, 0x60) ||
                   bmp.begin(BMP280_ADDRESS, BMP280_CHIPID) || bmp.begin(BMP280_ADDRESS, 0x60);
    if (baro.present) {
        bmp.setSampling(Adafruit_BMP280::MODE_NORMAL, Adafruit_BMP280::SAMPLING_X2,
                        Adafruit_BMP280::SAMPLING_X16, Adafruit_BMP280::FILTER_X16,
                        Adafruit_BMP280::STANDBY_MS_500);
    }
    Serial.printf("BMP280: %s\n", baro.present ? "найден" : "не найден");
    histLoad();
}

void readBaro() {
    if (!baro.present) return;
    float pa = bmp.readPressure();
    bool ok = !isnan(pa) && pa > 30000 && pa < 120000;
    if (ok) baro.hpa = pa / 100;
    baro.ok = ok;
    baro.version++;

    if (ok && timeValid()) {
        uint32_t now = time(nullptr);
        if (hist.count == 0 || now - hist.lastEpoch >= PRESSURE_SAMPLE_SEC) histPush(baro.hpa, now);
    }
}

// Прогноз по барометрической тенденции за 3 часа (упрощённо, в духе Zambretti)
enum Forecast : uint8_t { FC_NOBARO, FC_COLLECT, FC_STORM, FC_RAIN, FC_WORSE, FC_STEADY, FC_BETTER, FC_CLEAR };

Forecast pressureForecast() {
    if (!baro.present || !baro.ok) return FC_NOBARO;
    float d;
    if (!pressureTrend(d)) return FC_COLLECT;
    float sea = baro.hpa / powf(1 - ALTITUDE_M / 44330.0f, 5.255f);  // приведённое к уровню моря
    if (d <= -6.0f) return FC_STORM;
    if (d <= -2.5f || (d <= -0.8f && sea < 1000)) return FC_RAIN;
    if (d <= -0.8f) return FC_WORSE;
    if (d >= 2.5f) return FC_CLEAR;
    if (d >= 0.8f) return FC_BETTER;
    return FC_STEADY;
}

// =====================================================================
//  DHT22
// =====================================================================
void readIndoor() {
    TempAndHumidity th = dht.getTempAndHumidity();
    bool ok = dht.getStatus() == DHTesp::ERROR_NONE && !isnan(th.temperature) && !isnan(th.humidity);
    if (ok) {
        indoor.t = th.temperature + INDOOR_TEMP_OFFSET;
        indoor.h = th.humidity;
        indoor.at = millis();
        indoor.everOk = true;
    } else {
        Serial.printf("DHT22 error: %s\n", dht.getStatusString());
    }
    indoor.lastOk = ok;
    indoor.version++;
}

// =====================================================================
//  Цвета: тема «Графит»
// =====================================================================
#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
// Точно нейтральный серый в RGB565: зелёный (6 бит) подогнан под красный и синий (5 бит).
// Обычный RGB(0x24,0x24,0x24) даёт заметный зелёный оттенок на тёмных тонах.
#define GREY5(r5) (uint16_t)(((r5) << 11) | (((((r5) * 63 + 15) / 31)) << 5) | (r5))

#define HEX565(x) RGB(((x) >> 16) & 0xFF, ((x) >> 8) & 0xFF, (x) & 0xFF)

// Темы оформления: выбираются в настройках (шестерёнка в правом нижнем углу главного экрана),
// номер темы хранится в EEPROM и переживает перезагрузку.
struct Theme {
    const char* name;
    bool light;
    uint16_t bg, card, line, text, text2, dim, cloud, accent, good, bad, warn, holiday, obs, btn, seg;
};

const Theme THEMES[] = {
    // name            light  bg               card             line             text             text2            dim              cloud            accent           good             bad              warn             holiday          obs              btn              seg (цифры часов)
    {"Графит",         true , HEX565(0xEDF2F7), HEX565(0xFFFFFF), HEX565(0xB6CADA), HEX565(0x182536), HEX565(0x52647A), HEX565(0x62758A), HEX565(0x57748C), HEX565(0x007F83), HEX565(0x087D55), HEX565(0xC43D49), HEX565(0xB56800), HEX565(0xC43D49), HEX565(0xA74819), HEX565(0xDCE8F1), HEX565(SEG_COLOR)},
};
constexpr int THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);
Theme theme = THEMES[0];
uint8_t themeIdx = 0;

// Цвета — из текущей темы (раньше были константами; имена прежние)
#define C_BG      (theme.bg)
#define C_CARD    (theme.card)
#define C_LINE    (theme.line)       // разделители и контуры
#define C_TEXT    (theme.text)
#define C_TEXT2   (theme.text2)      // вторичный текст
#define C_DIM     (theme.dim)        // устаревшие данные
#define C_CLOUD   (theme.cloud)
#define C_ACCENT  (theme.accent)
#define C_GOOD    (theme.good)
#define C_BAD     (theme.bad)
#define C_WARN    (theme.warn)
#define C_HOLIDAY (theme.holiday)    // государственные праздники и выходные
#define C_OBS     (theme.obs)        // церковные, народные, памятные даты
#define C_BTN     (theme.btn)

// =====================================================================
//  Шрифты
// =====================================================================
enum FontId : uint8_t { F_NONE, F_S, F_M, F_T };
FontId curFont = F_NONE;

void useFont(FontId f) {
    if (f == curFont) return;
    if (curFont != F_NONE) tft.unloadFont();
    switch (f) {
        case F_S:    tft.loadFont(font_s); break;
        case F_M:    tft.loadFont(font_m); break;
        case F_T:    tft.loadFont(font_t); break;
        default: break;
    }
    curFont = f;
}

// Текст сглаженным шрифтом. fill=true — фон ячейки закрашивается цветом bg (без мерцания),
// pad — ширина области, которая очищается целиком (для текста переменной длины).
void txt(const char* s, int x, int y, FontId f, uint16_t fg, uint16_t bg = C_BG,
         uint8_t datum = TL_DATUM, int pad = 0, bool fill = true) {
    useFont(f);
    tft.setTextDatum(datum);
    tft.setTextColor(fg, bg, fill);
    int w = tft.textWidth(s);
    if (*s) tft.drawString(s, x, y);
    if (pad > w) {
        int h = tft.fontHeight();
        int extra = pad - w;
        switch (datum) {
            case TL_DATUM: tft.fillRect(x + w, y, extra, h, bg); break;
            case TR_DATUM: tft.fillRect(x - pad, y, extra, h, bg); break;
            case TC_DATUM:
                tft.fillRect(x - pad / 2, y, extra / 2 + 1, h, bg);
                tft.fillRect(x + w / 2, y, extra / 2 + 1, h, bg);
                break;
            default: break;
        }
    }
}

// ---------- без мерцания: не перерисовывать то, что уже на экране ----------
// Экраны данных обновляются раз в минуту, но значения меняются редко. Элементы, которые
// рисуются «стереть → нарисовать» (плашки, иконки), сначала сверяются с кэшем: тот же текст
// и цвета на том же месте — ничего не трогаем. Кэш сбрасывается при полной перерисовке экрана.
uint32_t hashStr(const char* s, uint32_t h = 2166136261u) {
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}
uint32_t hashMix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

struct DrawCacheEntry { int16_t x, y; uint32_t h; };
constexpr int DRAW_CACHE_N = 48;
DrawCacheEntry drawCache[DRAW_CACHE_N];
int drawCacheN = 0;

void drawCacheReset() { drawCacheN = 0; }

// true — на месте (x, y) уже нарисовано ровно это (h); иначе запоминает и возвращает false
bool drawnAlready(int x, int y, uint32_t h) {
    for (int i = 0; i < drawCacheN; i++) {
        if (drawCache[i].x == x && drawCache[i].y == y) {
            if (drawCache[i].h == h) return true;
            drawCache[i].h = h;
            return false;
        }
    }
    if (drawCacheN < DRAW_CACHE_N) drawCache[drawCacheN++] = {(int16_t)x, (int16_t)y, h};
    return false;
}

// Строка в окне прокрутки без мерцания: фон под буквами рисуется вместе с ними (fill),
// остаток ширины и промежутки сверху/снизу строки закрашиваются отдельно — заранее
// ничего не стирается, поэтому при листании текст не «моргает».
// Строка занимает [rowY, rowY + rowH), текст рисуется с y (rowY <= y).
void txtRow(const char* t, int x, int y, int w, int rowY, int rowH, FontId f, uint16_t fg, uint16_t bg) {
    useFont(f);
    const int fh = tft.fontHeight();
    if (y > rowY) tft.fillRect(x, rowY, w, y - rowY, bg);
    if (*t) txt(t, x, y, f, fg, bg, TL_DATUM, w);
    else tft.fillRect(x, y, w, min(fh, rowY + rowH - y), bg);
    if (y + fh < rowY + rowH) tft.fillRect(x, y + fh, w, rowY + rowH - y - fh, bg);
}

// Полоса прокрутки без мерцания: дорожка и ползунок рисуются встык, без стирания
void drawScrollbar(int bx, int y0, int track, int bw, int thumbY, int thumb, uint16_t bg) {
    (void)bg;
    thumbY = constrain(thumbY, y0, y0 + track - thumb);
    if (thumbY > y0) tft.fillRect(bx, y0, bw, thumbY - y0, C_LINE);
    tft.fillRect(bx, thumbY, bw, thumb, C_ACCENT);
    if (thumbY + thumb < y0 + track) tft.fillRect(bx, thumbY + thumb, bw, y0 + track - thumbY - thumb, C_LINE);
}

// =====================================================================
//  Форматирование (русские разделители: "1 234,56")
// =====================================================================
void fmtNum(char* out, size_t n, double v, int dec, bool sign = false) {
    char fmt[8], raw[32];
    snprintf(fmt, sizeof(fmt), "%%.%df", dec);
    snprintf(raw, sizeof(raw), fmt, fabs(v));

    char* dot = strchr(raw, '.');
    int intLen = dot ? (int)(dot - raw) : (int)strlen(raw);
    bool zero = (strspn(raw, "0.") == strlen(raw));

    size_t j = 0;
    auto put = [&](char c) { if (j + 1 < n) out[j++] = c; };
    if (v < 0 && !zero) put('-');
    else if (sign && v > 0 && !zero) put('+');
    for (int i = 0; i < intLen; i++) {
        if (i > 0 && (intLen - i) % 3 == 0) put(' ');
        put(raw[i]);
    }
    if (dot) {
        put(',');
        for (const char* p = dot + 1; *p; p++) put(*p);
    }
    out[j] = '\0';
}

void fmtPct(char* out, size_t n, float p) {
    char b[16];
    fmtNum(b, sizeof(b), p, 2, true);
    snprintf(out, n, "%s%%", b);
}

void fmtPrice(char* out, size_t n, float v) {
    fmtNum(out, n, v, v >= 10000 ? 0 : (v >= 1000 ? 1 : (v >= 10 ? 2 : 3)));
}

void fmtAge(long age, char* buf, size_t n) {
    if (age < 0) snprintf(buf, n, "нет данных");
    else if (age < 60) snprintf(buf, n, "только что");
    else if (age < 3600) snprintf(buf, n, "%ld мин назад", age / 60);
    else if (age < 86400) snprintf(buf, n, "%ld ч назад", age / 3600);
    else snprintf(buf, n, "%ld дн назад", age / 86400);
}

uint16_t pctColor(float p) {
    if (p > 0.005f) return C_GOOD;
    if (p < -0.005f) return C_BAD;
    return C_TEXT2;
}

void staleLine(char* out, size_t n, const Section& s, long limit) {
    if (!isStale(s, limit)) {
        out[0] = '\0';
        return;
    }
    char ag[32];
    fmtAge(ageNow(s), ag, sizeof(ag));
    const char* why = !linkOk ? linkErr : (!s.ok ? "ошибка источника" : "данные устарели");
    snprintf(out, n, "%s, %s", why, ag);
}

// =====================================================================
//  Отрисовка: общее
// =====================================================================
enum Screen : uint8_t { S_CLOCK, S_TIMER, S_NEWYEAR, S_PLANETS, S_GRAPH, S_RATES, S_MARKETS, S_LOSSES, S_CALC, S_COUNT };
bool calOpen = false;   // окно календаря открыто поверх экранов (касание часов)
Screen current = S_CLOCK;
Screen homeScreen();    // главный экран, а 31 декабря и 1 января — праздничная страница
enum Decor : uint8_t {
    DEC_NONE, DEC_XMAS, DEC_MAR8, DEC_MAY1, DEC_MAY9, DEC_RUSSIA, DEC_UKRAINE,
    // шуточные праздники (calend.ru, «Необычные праздники»)
    DEC_SNOWMAN, DEC_HUGS, DEC_NONET, DEC_BRICKS, DEC_GROUNDHOG, DEC_BATTERY, DEC_CATS, DEC_PI,
    DEC_LAUGH, DEC_STARWARS, DEC_TOWEL, DEC_LADYBUG, DEC_SELFIE, DEC_UFO, DEC_CHOCO, DEC_EMOJI,
    DEC_TRAFFIC,
    DEC_LEFTY, DEC_TELNYASHKA, DEC_LAZY, DEC_DOG, DEC_BEARD, DEC_GLASS, DEC_PIRATE, DEC_SMILE, DEC_EGG,
    DEC_TIE, DEC_TEDDY, DEC_PUMPKIN, DEC_COFFEE, DEC_BLACKCAT, DEC_DEDMOROZ, DEC_RECORD, DEC_SHOPPING,
    DEC_NINJA, DEC_SLEEP, DEC_MITTEN, DEC_PAPERFLAKE,
    DEC_COUNT
};
// Отладка праздников (HOLIDAY_DEBUG): 0 — по календарю, 1..6 — украшения (как Decor),
// 7 — праздничная страница «31 декабря», 8 — «1 января»
constexpr uint8_t HDBG_COUNT = DEC_COUNT + 2;   // + «31 декабря» и «1 января»
uint8_t holidayDbg = 0;
const char* decorName(uint8_t i);
Decor decorToday();     // праздник сегодня — украшаем главный экран
const char* decorGreeting(Decor d);
void decorDraw(Decor d, bool full);

const char* dayNames[] = {"воскресенье", "понедельник", "вторник", "среда",
                          "четверг", "пятница", "суббота"};
const char* monthsGen[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля",
                           "августа", "сентября", "октября", "ноября", "декабря"};
const char* monthsShort[] = {"янв", "фев", "мар", "апр", "мая", "июн", "июл",
                             "авг", "сен", "окт", "ноя", "дек"};
const char* monthsShortNom[] = {"Янв", "Фев", "Мар", "Апр", "Май", "Июн", "Июл",
                                "Авг", "Сен", "Окт", "Ноя", "Дек"};
const char* monthsNom[] = {"Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль",
                           "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};
const char* calDays[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};

constexpr int FOOTER_Y = 286;
constexpr int DBG_BTN_X = 56, DBG_BTN_Y = 284, DBG_BTN_W = 104, DBG_BTN_H = 30;   // кнопка DEBUG (HOLIDAY_DEBUG), правее меню
constexpr int SET_BTN_X = W - 46, SET_BTN_Y = 284, SET_BTN_W = 40, SET_BTN_H = 30;   // касание: угол 56x48
constexpr int MENU_BTN_X = 6, MENU_BTN_Y = 286, MENU_BTN_W = 40, MENU_BTN_H = 28;   // кнопка меню слева снизу
constexpr int MENU_CORNER = 56, MENU_TAP_Y = 284;   // зона касания кнопки меню: левый нижний угол

void drawMenuButton();

constexpr int HOME_TAP_Y = 288;   // нижняя полоса: касание правее меню возвращает на главный экран

// Нижняя панель: только кнопка меню слева (точек-индикаторов и подсказок нет)
void drawBottomBar() {
    if (current == S_GRAPH) return;                  // графики возвращаются на главный по любому касанию
    drawMenuButton();
}

void drawChrome() {
    drawCacheReset();             // экран стирается целиком — всё нарисуем заново
    tft.fillScreen(C_BG);
    drawBottomBar();
}

void panel(int x, int y, int w, int h) {
    tft.fillSmoothRoundRect(x, y, w, h, 16, C_CARD, C_BG);
    if (C_BG == C_CARD) tft.drawRoundRect(x, y, w, h, 16, C_LINE);
}

void drawTitle(const char* s) {
    tft.fillRoundRect(14, 14, 5, 23, 2, C_ACCENT);
    txt(s, 30, 6, F_T, C_TEXT);
}

void drawFooter(const Section& s, long limit) {
    char buf[96];
    bool stale = isStale(s, limit);
    if (stale) {
        staleLine(buf, sizeof(buf), s, limit);
    } else {
        char ag[32];
        fmtAge(ageNow(s), ag, sizeof(ag));
        snprintf(buf, sizeof(buf), "обновлено %s", ag);
    }
    txt(buf, CX, FOOTER_Y, F_S, stale ? C_WARN : C_TEXT2, C_BG, TC_DATUM, 364);
}

bool needsUpdate(bool full, uint32_t& ver, unsigned long& last) {
    if (full || ver != dataVersion || millis() - last > AGE_REDRAW_MS) {
        ver = dataVersion;
        last = millis();
        return true;
    }
    return false;
}

// =====================================================================
//  Иконки погоды
// =====================================================================
const char* weatherText(WeatherIcon ic) {
    switch (ic) {
        case W_SUN:
        case W_MOON:  return "ясно";
        case W_FOG:   return "туман";
        case W_CLOUD: return "облачно";
        case W_RAIN:  return "дождь";
        case W_SNOW:  return "снег";
        case W_STORM: return "гроза";
        default:      return "нет данных";
    }
}

// =====================================================================
//  Семисегментные цифры с анимацией "змейка"
// =====================================================================
#define RGBHEX(x) RGB(((x) >> 16) & 0xFF, ((x) >> 8) & 0xFF, (x) & 0xFF)

// k = 0..256: 0 — цвет a, 256 — цвет b
uint16_t lerp565(uint16_t a, uint16_t b, int k) {
    int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
    int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + (br - ar) * k / 256;
    int g = ag + (bg - ag) * k / 256;
    int bl = ab + (bb - ab) * k / 256;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

struct SegDigit {
    int16_t x = 0, y = 0, w = 0, h = 0, t = 0;  // положение, размер, толщина сегмента
    uint16_t stagger = 0, dur = 0;              // задержка между сегментами и длительность, мс
    uint16_t on = 0, off = 0;                   // цвет горящего и погасшего сегмента
    uint8_t to = 0;                             // целевая маска сегментов
    uint8_t settled = 0x7F;                     // какие сегменты уже в конечном состоянии
    unsigned long start = 0;
    bool anim = false;
};

//                            0     1     2     3     4     5     6     7     8     9
const uint8_t SEG_MASK[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
const uint8_t SNAKE[7] = {0, 1, 6, 4, 3, 2, 5};  // порядок "змейки": a b g e d c f

// Горизонтальный сегмент-шестиугольник: острия в x0 и x1, ось на cy, полутолщина hw
void segH(int x0, int x1, int cy, int hw, uint16_t c) {
    tft.fillRect(x0 + hw, cy - hw, x1 - x0 - 2 * hw + 1, 2 * hw + 1, c);
    tft.fillTriangle(x0, cy, x0 + hw, cy - hw, x0 + hw, cy + hw, c);
    tft.fillTriangle(x1, cy, x1 - hw, cy - hw, x1 - hw, cy + hw, c);
}

void segV(int cx, int y0, int y1, int hw, uint16_t c) {
    tft.fillRect(cx - hw, y0 + hw, 2 * hw + 1, y1 - y0 - 2 * hw + 1, c);
    tft.fillTriangle(cx, y0, cx - hw, y0 + hw, cx + hw, y0 + hw, c);
    tft.fillTriangle(cx, y1, cx - hw, y1 - hw, cx + hw, y1 - hw, c);
}

void drawSeg(const SegDigit& d, int s, uint16_t c) {
    const int hw = d.t / 2;
    const int g = d.t >= 9 ? 2 : 1;                  // зазор между сегментами
    const int L = d.x + hw, R = d.x + d.w - 1 - hw;  // оси вертикальных сегментов
    const int T = d.y + hw, B = d.y + d.h - 1 - hw;  // оси горизонтальных
    const int Mid = d.y + (d.h - 1) / 2;
    switch (s) {
        case 0: segH(L + g, R - g, T, hw, c); break;    // a
        case 1: segV(R, T + g, Mid - g, hw, c); break;  // b
        case 2: segV(R, Mid + g, B - g, hw, c); break;  // c
        case 3: segH(L + g, R - g, B, hw, c); break;    // d
        case 4: segV(L, Mid + g, B - g, hw, c); break;  // e
        case 5: segV(L, T + g, Mid - g, hw, c); break;  // f
        case 6: segH(L + g, R - g, Mid, hw, c); break;  // g
    }
}

void segDrawAll(SegDigit& d, uint8_t mask) {
    for (int s = 0; s < 7; s++) drawSeg(d, s, ((mask >> s) & 1) ? d.on : d.off);
    d.to = mask;
    d.settled = 0x7F;
    d.anim = false;
}

void segSet(SegDigit& d, uint8_t mask) {
    if (mask == d.to) return;
    if (d.anim) segDrawAll(d, d.to);  // предыдущая анимация не успела — доводим мгновенно
#if CLOCK_ANIM
    uint8_t changed = d.to ^ mask;
    d.to = mask;
    d.settled = (uint8_t)(~changed & 0x7F);
    d.start = millis();
    d.anim = true;
#else
    segDrawAll(d, mask);
#endif
}

// Кадр анимации: сегменты включаются по очереди "змейкой" со вспышкой, гаснущие плавно тускнеют
void segUpdate(SegDigit& d) {
    if (!d.anim) return;
    long el = (long)(millis() - d.start);
    for (int k = 0; k < 7; k++) {
        int s = SNAKE[k];
        if ((d.settled >> s) & 1) continue;
        long t = el - (long)k * d.stagger;
        if (t < 0) continue;  // очередь этого сегмента ещё не пришла
        bool on = (d.to >> s) & 1;
        if (t >= d.dur) {
            drawSeg(d, s, on ? d.on : d.off);
            d.settled |= 1 << s;
            continue;
        }
        int p = (int)(t * 256 / d.dur);
        uint16_t c;
        if (on) c = (p < 100) ? lerp565(d.off, C_TEXT, p * 256 / 100)            // вспышка
                              : lerp565(C_TEXT, d.on, (p - 100) * 256 / 156);   // остывание
        else c = lerp565(d.on, d.off, p);
        drawSeg(d, s, c);
    }
    if (d.settled == 0x7F) d.anim = false;
}

// =====================================================================
//  Экран 1: часы, дата и три карточки
// =====================================================================
constexpr int CLOCK_Y = 17, COLON_X = 202, DATE_Y = 118;
constexpr int CARD_Y = 156;
constexpr int CARD_H = 124;
constexpr int CARD_W = 148;
constexpr int CARD_X[3] = {12, 166, 320};
constexpr int CARD_PAD = 12;
constexpr int CARD_IN = CARD_W - 2 * CARD_PAD;   // ширина содержимого
constexpr int CARD_LBL = 8, CARD_VAL = 30, CARD_L2 = 68, CARD_L3 = 92;   // строки карточки

#include "ui_art.h"

// Декодируем серии прямо из флеша, одна строка занимает до 120 байт.
void drawMask(int x, int y, int w, int h, const uint8_t* src, const uint16_t* palette) {
    uint16_t line[60];
    int left = 0;
    uint16_t color = 0;
    tft.startWrite();
    tft.setAddrWindow(x, y, w, h);
    for (int row = 0; row < h; row++) {
        for (int i = 0; i < w; i++) {
            if (!left) {
                uint8_t run = pgm_read_byte(src);
                ++src;
                left = 1 + (run >> 4);
                color = palette[run & 15];
            }
            line[i] = color;
            left--;
        }
        tft.pushColors(line, w);
    }
    tft.endWrite();
}

// Порядок масок sky: WeatherIcon и три дополнительных показателя.
enum SkyMetric : uint8_t { SKY_WIND = W_STORM + 1, SKY_HUM, SKY_PRESS };
void drawWeatherIcon(int cx, int cy, uint8_t ic, bool dim, uint16_t bg) {
    if (ic > SKY_PRESS) ic = W_UNKNOWN;
    bool warm = ic == W_SUN || ic == W_MOON || ic == W_CLOUD || ic == W_STORM;
    uint16_t accent = dim ? C_DIM : warm ? C_WARN : C_ACCENT;
    uint16_t body = dim ? C_DIM : ic >= W_CLOUD && ic <= W_STORM ? C_CLOUD : C_TEXT;
    uint16_t palette[16];
    for (int i = 0; i < 8; ++i) {
        palette[i] = lerp565(bg, accent, i * 256 / 7);
        palette[i + 8] = lerp565(bg, body, i * 256 / 7);
    }
    drawMask(cx - 18, cy - 18, 36, 36, skyData + pgm_read_word(skyOffset + ic), palette);
}

void drawDigit(int x, int y, int d, bool big, uint16_t fg) {
    uint16_t palette[16];
    for (int i = 0; i < 16; i++) palette[i] = lerp565(C_BG, fg, i * 256 / 15);
    if (big) drawMask(x, y, 60, 96, faceData + pgm_read_word(faceOffset + d), palette);
    else drawMask(x, y, 30, 48, smallData + pgm_read_word(smallOffset + d), palette);
}

void drawTime(struct tm* t, bool full) {
    static int8_t digits[6];
    static uint8_t phase[6];
    static unsigned long changed;
    static int colon = -1;
    const int xs[] = {60, 124, 220, 284, 358, 391};
    int values[] = {t->tm_hour, t->tm_min, t->tm_sec};
    unsigned long now = millis();
    if (full || digits[5] != t->tm_sec % 10) changed = now;
    int step = min(3UL, (now - changed) / 40);
    for (int i = 0; i < 6; i++) {
        int d = values[i / 2] / (i % 2 ? 1 : 10) % 10;
        if (full || digits[i] != d) {
            digits[i] = d;
            phase[i] = 0;
        }
        int level = full || !CLOCK_ANIM ? 4 : step + 1;
        if (phase[i] >= level) continue;
        phase[i] = level;
        uint16_t c = i < 4 ? theme.seg : C_ACCENT;
        drawDigit(xs[i], CLOCK_Y + (i < 4 ? 0 : 48), d, i < 4, lerp565(C_BG, c, 96 + level * 40));
    }
    int level = CLOCK_ANIM ? 256 - min(10UL, (now - changed) / 80) * 13 : 256;
    if (full || level != colon) {
        colon = level;
        for (int y : {30, 66})
            tft.fillSmoothCircle(COLON_X, CLOCK_Y + y, 7, lerp565(C_BG, C_ACCENT, level), C_BG);
    }
}

const char* plural(int n, const char* one, const char* few, const char* many) {
    n = abs(n) % 100;
    if (n >= 11 && n <= 19) return many;
    switch (n % 10) {
        case 1: return one;
        case 2: case 3: case 4: return few;
        default: return many;
    }
}

// Баланс: сумма, на сколько дней хватит при ежедневном списании и по какое число оплачено
int balanceDays() { return M.balance > 0 ? (int)floorf(M.balance / DAILY_CHARGE_RUB + 1e-4f) : 0; }

// Значок восхода/заката: полсолнца над горизонтом и стрелка вверх/вниз. Рамка 24x22, (x, y) — левый верх
void drawSunEvent(int x, int y, bool up, uint16_t c, uint16_t bg) {
    const int cx = x + 12, hy = y + 16;
    tft.fillRect(x, y, 24, 22, bg);
    tft.fillCircle(cx, hy, 6, c);
    tft.fillRect(x, hy + 1, 24, 6, bg);                       // нижняя половина — «за горизонтом»
    tft.drawFastHLine(x, hy + 2, 24, c);                      // горизонт
    tft.drawLine(cx - 10, hy - 1, cx - 8, hy - 1, c);         // лучи
    tft.drawLine(cx + 8, hy - 1, cx + 10, hy - 1, c);
    tft.drawLine(cx - 8, hy - 7, cx - 6, hy - 5, c);
    tft.drawLine(cx + 8, hy - 7, cx + 6, hy - 5, c);
    if (up) tft.fillTriangle(cx, y, cx - 4, y + 5, cx + 4, y + 5, c);
    else tft.fillTriangle(cx - 4, y, cx + 4, y, cx, y + 5, c);
}

// Карточка 1: сверху баланс одной строкой (₽ в цветном кружке и сумма без копеек),
// ниже — восход и закат. Касание карточки — окно с подробностями о балансе.
void drawBalanceCard() {
    const int x0 = CARD_X[0], x = x0 + CARD_PAD;
    const bool stale = isStale(M.balanceS, STALE_BALANCE_SEC);
    char v[24] = "—";
    uint16_t cc = C_DIM, vc = C_DIM;
    if (M.balanceS.has) {
        fmtNum(v, sizeof(v), roundf(M.balance), 0);
        uint16_t lvl = M.balance > 0 ? (balanceDays() <= BALANCE_BAD_DAYS ? C_BAD
                       : (balanceDays() <= BALANCE_WARN_DAYS ? C_WARN : C_GOOD)) : C_BAD;
        cc = stale ? C_DIM : lvl;
        vc = stale ? C_DIM : (lvl == C_GOOD ? C_TEXT : lvl);
    }
    if (!drawnAlready(x0 + 1, CARD_Y + 1, cc)) {
        tft.fillSmoothCircle(x + 12, CARD_Y + 26, 13, cc, C_CARD);
        useFont(F_S);
        txt("₽", x + 12, CARD_Y + 26 - tft.fontHeight() / 2 + 1, F_S, C_BG, cc, TC_DATUM, 0, false);
    }
    txt(v, x + 32, CARD_Y + 10, F_M, vc, C_CARD, TL_DATUM, CARD_IN - 32);
    tft.drawFastHLine(x, CARD_Y + 50, CARD_IN, C_LINE);

    const bool ws = isStale(M.weatherS, STALE_WEATHER_SEC) || !M.rise[0];
    if (!drawnAlready(x0 + 2, CARD_Y + 2, ws)) {
        drawSunEvent(x, CARD_Y + 60, true, ws ? C_DIM : C_WARN, C_CARD);
        drawSunEvent(x, CARD_Y + 92, false, ws ? C_DIM : C_OBS, C_CARD);
    }
    txt(M.rise[0] ? M.rise : "—:—", x + 32, CARD_Y + 54, F_M, ws ? C_DIM : C_TEXT, C_CARD, TL_DATUM, CARD_IN - 32);
    txt(M.set[0] ? M.set : "—:—", x + 32, CARD_Y + 86, F_M, ws ? C_DIM : C_TEXT, C_CARD, TL_DATUM, CARD_IN - 32);
}

// Дома: температура и влажность (DHT22), давление и его изменение за 3 часа (BMP280)
void drawIndoorCard() {
    const int x = CARD_X[1] + CARD_PAD;
    const int xr = CARD_X[1] + CARD_W - CARD_PAD;
    txt("Дома", x, CARD_Y + CARD_LBL, F_S, C_ACCENT, C_CARD);

    bool fresh = indoorFresh();
    char tb[20] = "—", hb[20] = "", nb[16];
    if (indoor.everOk) {
        fmtNum(nb, sizeof(nb), indoor.t, 1);
        snprintf(tb, sizeof(tb), "%s°", nb);
        fmtNum(nb, sizeof(nb), indoor.h, 0);
        snprintf(hb, sizeof(hb), "%s%%", nb);
    }
    txt(tb, x, CARD_Y + CARD_VAL, F_M, fresh ? C_TEXT : C_DIM, C_CARD, TL_DATUM, 76);
    txt(hb, xr, CARD_Y + CARD_VAL + 7, F_S, fresh ? C_ACCENT : C_DIM, C_CARD, TR_DATUM, 48);

    char l2[48] = "", l3[48] = "";
    uint16_t c2 = C_TEXT, c3 = C_TEXT2;
    float d;
    bool trend = pressureTrend(d);
    if (!baro.present) {
        strcpy(l2, "нет BMP280");
        c2 = C_WARN;
    } else if (!baro.ok) {
        strcpy(l2, "BMP молчит");
        c2 = C_WARN;
    } else {
        fmtNum(nb, sizeof(nb), baro.hpa * 0.750062f, 0);
        const char* arrow = !trend ? "" : (d >= 0.8f ? " ↗" : (d <= -0.8f ? " ↘" : " →"));
        snprintf(l2, sizeof(l2), "%s мм%s", nb, arrow);
        if (trend) {
            fmtNum(nb, sizeof(nb), d * 0.750062f, 1, true);
            snprintf(l3, sizeof(l3), "%s мм за 3ч", nb);
        } else {
            strcpy(l3, "сбор данных");
            c3 = C_DIM;
        }
    }
    if (!fresh) {                       // проблема с DHT22 важнее
        strcpy(l3, indoor.everOk ? "DHT молчит" : "нет DHT22");
        c3 = C_WARN;
    }
    txt(l2, x, CARD_Y + CARD_L2, F_S, c2, C_CARD, TL_DATUM, CARD_IN);
    txt(l3, x, CARD_Y + CARD_L3, F_S, c3, C_CARD, TL_DATUM, CARD_IN);
}

// Строка прогноза по давлению в карточке "На улице"
void drawForecastLine(Forecast fc) {
    const char* t = "";
    uint16_t c = C_TEXT2;
    switch (fc) {
        case FC_NOBARO:  t = "нет прогноза";    c = C_DIM;   break;
        case FC_COLLECT: t = "сбор данных";     c = C_DIM;   break;
        case FC_STORM:   t = "↓ буря";          c = C_BAD;   break;
        case FC_RAIN:    t = "↓ к осадкам";     c = C_WARN;  break;
        case FC_WORSE:   t = "↘ ухудшение";     c = C_WARN;  break;
        case FC_STEADY:  t = "→ стабильно";     c = C_TEXT2; break;
        case FC_BETTER:  t = "↗ улучшение";     c = C_GOOD;  break;
        case FC_CLEAR:   t = "↑ ясно";          c = C_GOOD;  break;
    }
    txt(t, CARD_X[2] + CARD_PAD, CARD_Y + CARD_L3, F_S, c, C_CARD, TL_DATUM, CARD_IN);
}

// На улице: погода сейчас (с сервера) и прогноз по давлению (с барометра)
void drawOutdoorCard() {
    const int x0 = CARD_X[2];
    const int x = x0 + CARD_PAD;
    txt("На улице", x, CARD_Y + CARD_LBL, F_S, C_ACCENT, C_CARD);

    bool stale = isStale(M.weatherS, STALE_WEATHER_SEC);
    char tb[20] = "—", nb[16];
    if (M.weatherS.has) {
        fmtNum(nb, sizeof(nb), M.temp, 0, true);
        snprintf(tb, sizeof(tb), "%s°", nb);
    }
    txt(tb, x, CARD_Y + CARD_VAL, F_M, stale ? C_DIM : C_TEXT, C_CARD, TL_DATUM, 76);

    uint8_t icon = M.weatherS.has ? M.icon : W_UNKNOWN;
    if (!drawnAlready(x0 + 90, CARD_Y + 12, hashMix(icon, stale))) {
        tft.fillSmoothRoundRect(x0 + 92, CARD_Y + 12, 44, 44, 12, C_BTN, C_CARD);
        drawWeatherIcon(x0 + 114, CARD_Y + 34, icon, stale, C_BTN);
    }

    const char* desc = !M.weatherS.has ? "нет данных" : (M.desc[0] ? M.desc : weatherText(M.icon));
    useFont(F_S);
    if (tft.textWidth(desc) > CARD_IN) desc = weatherText(M.icon);
    txt(desc, x, CARD_Y + CARD_L2, F_S, stale ? C_DIM : C_TEXT2, C_CARD, TL_DATUM, CARD_IN);
    drawForecastLine(pressureForecast());
}

void drawStatusBar() {
    char buf[96] = "";
    if (!linkOk) snprintf(buf, sizeof(buf), "Нет связи с сервером: %s", linkErr);
    else if (decorToday()) snprintf(buf, sizeof(buf), "%s", decorGreeting(decorToday()));
#if HOLIDAY_DEBUG
    // отладка: справа от кнопки DEBUG — номер и что сейчас показано
    char d[96];
    if (holidayDbg == 0) snprintf(d, sizeof(d), "0/%d: %s", HDBG_COUNT - 1, decorName(0));
    else snprintf(d, sizeof(d), "%d/%d: %s", holidayDbg, HDBG_COUNT - 1, buf[0] ? buf : decorName(holidayDbg));
    if (linkOk) strlcpy(buf, d, sizeof(buf));
    const int x0 = DBG_BTN_X + DBG_BTN_W + 8, wMax = SET_BTN_X - 6 - x0;
    useFont(F_S);
    while (buf[0] && tft.textWidth(buf) > wMax) {          // длинное — обрезать, не заезжая на шестерёнку
        int l = strlen(buf) - 1;
        while (l > 0 && (buf[l] & 0xC0) == 0x80) l--;
        buf[l] = '\0';
    }
    txt(buf, x0, FOOTER_Y, F_S, C_WARN, C_BG, TL_DATUM, wMax);
#else
    txt(buf, CX, FOOTER_Y, F_S, C_WARN, C_BG, TC_DATUM, 2 * (SET_BTN_X - 6 - CX));   // не заезжая на шестерёнку
#endif
}

// Заметная кнопка DEBUG: следующий праздник (только при HOLIDAY_DEBUG)
void drawDebugButton() {
    const uint16_t bg = RGB(255, 140, 0), fg = RGB(20, 20, 20);
    tft.fillRoundRect(DBG_BTN_X, DBG_BTN_Y, DBG_BTN_W, DBG_BTN_H, 8, bg);
    useFont(F_S);
    txt("DEBUG ▶", DBG_BTN_X + DBG_BTN_W / 2, DBG_BTN_Y + (DBG_BTN_H - tft.fontHeight()) / 2, F_S, fg, bg, TC_DATUM, 0, false);
}

// Дата под часами: день недели красный в выходные, число — красное в государственный праздник
// и оранжевое в церковный/памятный
void drawDateLine(struct tm* t) {
    int year = t->tm_year + 1900, month = t->tm_mon + 1, day = t->tm_mday;
    bool weekend = (t->tm_wday == 0 || t->tm_wday == 6);
    int kind = holidayKindOn(year, month, day);

    char dn[8], rest[48];
    const char* wd = dayNames[t->tm_wday];
    snprintf(dn, sizeof(dn), "%d", day);
    snprintf(rest, sizeof(rest), " %s %d", monthsGen[t->tm_mon], year);

    useFont(F_M);
    int wWd = tft.textWidth(wd), wCm = tft.textWidth(", "), wDn = tft.textWidth(dn), wRest = tft.textWidth(rest);
    int x = CX - (wWd + wCm + wDn + wRest) / 2;
    tft.fillRect(20, DATE_Y, W - 40, tft.fontHeight(), C_BG);
    txt(wd, x, DATE_Y, F_M, weekend ? C_HOLIDAY : C_ACCENT);
    txt(", ", x + wWd, DATE_Y, F_M, C_TEXT2);
    txt(dn, x + wWd + wCm, DATE_Y, F_M, kind == HK_PUBLIC ? C_HOLIDAY : (kind == HK_OBS ? C_OBS : C_TEXT2));
    txt(rest, x + wWd + wCm + wDn, DATE_Y, F_M, C_TEXT2);
}

// Значок цитаты: две "запятые" как у кавычек “
void drawQuoteIcon(int x, int y, uint16_t c, uint16_t bg) {
    for (int k = 0; k < 2; k++) {
        int cx = x + 8 + k * 15, cy = y + 16;
        tft.fillSmoothCircle(cx, cy, 6, c, bg);
        tft.fillTriangle(cx - 6, cy - 1, cx - 1, cy - 5, cx + 3, y + 2, c);
    }
}

constexpr int QUOTE_ICON_X = 10, QUOTE_ICON_Y = 10;   // касание в углу 56x56 открывает цитаты

// ---------- Тема оформления: выбор, хранение в EEPROM ----------
constexpr int EE_SIZE = 128, EE_MAGIC_ADDR = 0, EE_THEME_ADDR = 1;
constexpr uint8_t EE_MAGIC = 0xC7;

void applyTheme(uint8_t i) {
    themeIdx = i < THEME_COUNT ? i : 0;
    theme = THEMES[themeIdx];
#if !CARDS_FILLED
    theme.card = theme.bg;                 // карточки — только контуром на фоне
#endif
}

void loadTheme() {
    EEPROM.begin(EE_SIZE);
    applyTheme(EEPROM.read(EE_MAGIC_ADDR) == EE_MAGIC ? EEPROM.read(EE_THEME_ADDR) : 0);
}

void saveTheme() {
    EEPROM.write(EE_MAGIC_ADDR, EE_MAGIC);
    EEPROM.write(EE_THEME_ADDR, themeIdx);
    EEPROM.commit();
}

// ---------- Кэш потерь на флеше (EEPROM) ----------
// Источник потерь бывает недоступен часами, а после перезагрузки часов экран был пустым.
// Последние полученные значения хранятся тут и показываются сразу при старте (как устаревшие,
// с возрастом), пока сервер не пришлёт свежие. Пишется только при смене данных — раз в сутки.
constexpr int EE_LOSS_ADDR = 16;
constexpr uint8_t EE_LOSS_MAGIC = 0x5A;
struct LossCache {
    uint8_t magic;
    uint32_t at;
    long day;
    Loss l[5];
};

void saveLossCache() {
    LossCache c;
    EEPROM.get(EE_LOSS_ADDR, c);
    if (c.magic == EE_LOSS_MAGIC && c.day == M.day && c.l[0].total == M.personnel.total &&
        c.l[0].inc == M.personnel.inc) return;                 // то же самое — флеш не трогаем
    c.magic = EE_LOSS_MAGIC;
    c.at = M.lossesS.at;
    c.day = M.day;
    c.l[0] = M.personnel;
    c.l[1] = M.tanks;
    c.l[2] = M.apv;
    c.l[3] = M.artillery;
    c.l[4] = M.uav;
    EEPROM.put(EE_LOSS_ADDR, c);
    EEPROM.commit();
}

void loadLossCache() {
    LossCache c;
    EEPROM.get(EE_LOSS_ADDR, c);
    if (c.magic != EE_LOSS_MAGIC || c.day <= 0) return;
    M.lossesS.has = true;
    M.lossesS.ok = false;                    // пока сервер не подтвердит — «устарели»
    M.lossesS.at = c.at;
    M.day = c.day;
    M.personnel = c.l[0];
    M.tanks = c.l[1];
    M.apv = c.l[2];
    M.artillery = c.l[3];
    M.uav = c.l[4];
}

// Шестерёнка: зубцы, колесо и отверстие
void drawGear(int cx, int cy, int r, uint16_t c, uint16_t bg) {
    for (int k = 0; k < 8; k++) {
        float a = k * PI / 4;
        tft.drawWideLine(cx + r * 0.55f * cosf(a), cy + r * 0.55f * sinf(a),
                         cx + r * cosf(a), cy + r * sinf(a), r * 0.42f, c, bg);
    }
    tft.fillSmoothCircle(cx, cy, r * 3 / 4, c, bg);
    tft.fillSmoothCircle(cx, cy, r * 3 / 10, bg, c);
}


// ---------- Меню экранов: кнопка слева снизу и иконки плиток ----------
bool menuOpen = false;   // открыто меню экранов (рисуется поверх текущего экрана)

void drawMenuButton() {
    tft.fillRoundRect(MENU_BTN_X, MENU_BTN_Y, MENU_BTN_W, MENU_BTN_H, 10, C_BTN);
    const int cx = MENU_BTN_X + MENU_BTN_W / 2, cy = MENU_BTN_Y + MENU_BTN_H / 2;
    for (int k = 0; k < 4; k++)
        tft.fillRoundRect(cx - 9 + k % 2 * 11, cy - 9 + k / 2 * 11, 7, 7, 2, k == 1 ? C_ACCENT : C_TEXT);
}

enum MenuIcon : uint8_t { MI_CLOCK, MI_TIMER, MI_HOLIDAY, MI_PLANETS, MI_RATES, MI_MARKETS, MI_LOSSES, MI_CALC, MI_SETTINGS };

void drawMenuItemIcon(uint8_t icon, int cx, int cy, uint16_t bg) {
    const uint16_t accents[] = {C_ACCENT, C_WARN, C_BAD, theme.light ? HEX565(0x7545B8) : HEX565(0xBAA3FF),
                                C_GOOD, C_ACCENT, C_BAD, C_WARN, C_ACCENT};
    uint16_t palette[16];
    for (int i = 0; i < 8; i++) {
        palette[i] = lerp565(bg, accents[icon], i * 256 / 7);
        palette[8 + i] = lerp565(bg, C_TEXT, i * 256 / 7);
    }
    drawMask(cx - 22, cy - 22, 44, 44, iconsData + pgm_read_word(iconsOffset + icon), palette);
}

// Порядок совпадает с detail() в tools/make_art.py.
enum DetailIcon : uint8_t { DI_PEOPLE, DI_TANK, DI_APV, DI_GUN, DI_UAV, DI_DATE, DI_HIDDEN, DI_WALLET, DI_PAID };
void drawDetail(DetailIcon icon, int cx, int cy, uint16_t accent, uint16_t bg) {
    uint16_t palette[16];
    for (int i = 0; i < 8; ++i) {
        palette[i] = lerp565(bg, accent, i * 256 / 7);
        palette[i + 8] = lerp565(bg, C_TEXT, i * 256 / 7);
    }
    drawMask(cx - 18, cy - 18, 36, 36, detailData + pgm_read_word(detailOffset + icon), palette);
}

// Шарик интернета: окружность, меридианы и параллели
void drawGlobe(int cx, int cy, int r, uint16_t c, uint16_t bg) {
    tft.fillCircle(cx, cy, r + 1, bg);
    tft.drawSmoothCircle(cx, cy, r, c, bg);
    tft.drawEllipse(cx, cy, r / 2, r, c);
    tft.drawFastVLine(cx, cy - r, 2 * r + 1, c);
    tft.drawFastHLine(cx - r, cy, 2 * r + 1, c);
    int dy = r / 2, hw = r * 7 / 8;
    tft.drawFastHLine(cx - hw, cy - dy, 2 * hw + 1, c);
    tft.drawFastHLine(cx - hw, cy + dy, 2 * hw + 1, c);
}

uint16_t netColor(NetLevel lv) {
    switch (lv) {
        case NL_OK:      return C_GOOD;
        case NL_PARTIAL: return C_WARN;
        case NL_DOWN:    return C_BAD;
        default:         return C_DIM;
    }
}

// Цвет шарика на главном экране: без связи с сервером итог неизвестен — серый
constexpr int NET_BTN_X = W - 50, NET_BTN_Y = 8, NET_BTN_W = 44, NET_BTN_H = 36;   // касание: правый верхний угол 56x56
void drawNetButton() {
    uint16_t c = netColor(linkOk ? netSum.level : NL_UNKNOWN);
    if (drawnAlready(NET_BTN_X, NET_BTN_Y, c)) return;      // цвет тот же — шарик не трогаем
    drawGlobe(NET_BTN_X + NET_BTN_W / 2, NET_BTN_Y + NET_BTN_H / 2, 12,
              netColor(linkOk ? netSum.level : NL_UNKNOWN), C_CARD);
}

void drawClock(struct tm* t, bool full) {
    static Decor decorShown = DEC_NONE;          // праздник начался/кончился — перерисовать экран
    if (decorToday() != decorShown) {
        decorShown = decorToday();
        full = true;
    }
    static int lastDay = -1;
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    static bool weatherStale = false;
    static uint32_t indoorVer = 0;
    static bool indoorWasFresh = false;

    if (full) {
        drawChrome();
        panel(6, 8, 44, 36);
        drawQuoteIcon(QUOTE_ICON_X + 3, QUOTE_ICON_Y + 3, C_ACCENT, C_CARD);
        panel(NET_BTN_X, NET_BTN_Y, NET_BTN_W, NET_BTN_H);
        tft.fillSmoothRoundRect(SET_BTN_X, SET_BTN_Y, SET_BTN_W, SET_BTN_H, 10, C_CARD, C_BG);
        drawGear(SET_BTN_X + SET_BTN_W / 2, SET_BTN_Y + SET_BTN_H / 2, 10, C_TEXT2, C_CARD);
        for (int i = 0; i < 3; i++) {
            panel(CARD_X[i], CARD_Y, CARD_W, CARD_H);
            if (i) tft.drawFastHLine(CARD_X[i] + CARD_PAD, CARD_Y + 65, CARD_IN, C_LINE);
        }
        lastDay = -1;
    }

    if (t->tm_mday != lastDay) {
        lastDay = t->tm_mday;
        drawDateLine(t);
    }

    drawTime(t, full);

    static uint32_t baroVer = 0;
    static Forecast lastFc = FC_NOBARO;

    bool inFresh = indoorFresh();
    if (full || indoorVer != indoor.version || baroVer != baro.version || inFresh != indoorWasFresh) {
        indoorVer = indoor.version;
        baroVer = baro.version;
        indoorWasFresh = inFresh;
        drawIndoorCard();
    }

    Forecast fc = pressureForecast();
    if (!full && fc != lastFc) drawForecastLine(fc);
    lastFc = fc;

    uint32_t prevVer = ver;
    if (needsUpdate(full, ver, lastAge)) {
        drawNetButton();   // шарик: связь с сервером и итог Internet checker
        drawBalanceCard();
        drawStatusBar();

        bool ws = isStale(M.weatherS, STALE_WEATHER_SEC);
        if (full || ver != prevVer || ws != weatherStale) {
            weatherStale = ws;
            drawOutdoorCard();
        }
    }
    if (decorToday()) decorDraw(decorToday(), full);
#if HOLIDAY_DEBUG
    if (full) drawDebugButton();                // поверх украшений в углу
#endif
}

// =====================================================================
//  Экран 2: календарь
// =====================================================================
int getDaysInMonth(int month, int year) {
    if (month == 1) return ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) ? 29 : 28;
    if (month == 3 || month == 5 || month == 8 || month == 10) return 30;
    return 31;
}

void drawCurrent(bool full);

// ---------------------------------------------------------------------
//  Календарь — отдельное окно, открывается касанием часов.
//  Слева сетка (дни месяца или 12 месяцев года), справа панель с выбранной датой.
// ---------------------------------------------------------------------
enum CalView : uint8_t { CV_DAYS, CV_MONTHS, CV_YEARS };   // как в Google: дни → месяцы → годы

struct CalState {
    CalView view = CV_DAYS;
    int year = 2000, month = 1;   // показываемый месяц (1..12)
    int sel = 0;                  // выбранный день в показываемом месяце, 0 — не выбран
    int drawnDay = -1;
    bool calc = false;            // открыт калькулятор дат
} cal;

// Где на экране прокручиваемый текст (календарь или читалка цитат — одновременно только одно)
struct ScrollArea {
    int x = 0, y0 = 0, y1 = 0, right = 0;   // right — правый край, у него полоса прокрутки
    uint16_t bg = 0;
    bool center = false;                    // короткий текст — по центру по вертикали
    int scroll = 0;                         // первая видимая строка
} sa;

// Левая часть: шапка и сетка
constexpr int CAL_COLW = 34, CAL_ROWH = 38;
constexpr int CAL_X0 = 8;
constexpr int CAL_GW = 7 * CAL_COLW;
constexpr int CAL_HDR_Y = 8, CAL_HDR_H = 36;
constexpr int CAL_BTN_W = 36;
constexpr int CAL_WD_Y = 52, CAL_GRID_Y = 80;
// Правая панель
constexpr int PNL_X = CAL_X0 + CAL_GW + 8, PNL_Y = 8;
constexpr int PNL_W = W - 8 - PNL_X, PNL_H = H - 16;
constexpr int PNL_PAD = 12, PNL_IN = PNL_W - 2 * PNL_PAD;
constexpr int PNL_BTN_Y = PNL_Y + PNL_H - 50, PNL_BTN_H = 38;
constexpr int PNL_HOL_Y = PNL_Y + 108;         // начало блока праздника в панели
constexpr int CALC_S = 40;                     // пиктограмма калькулятора дат в углу панели
constexpr int CALC_X = PNL_X + PNL_W - PNL_PAD - CALC_S + 4, CALC_Y = PNL_Y + 10;
constexpr int YEAR_MIN = 1970, YEAR_MAX = 2099;
int yearBlock(int y) { return YEAR_MIN + ((y - YEAR_MIN) / 12) * 12; }   // первый год плитки из 12
constexpr int PNL_FACTS_Y = PNL_BTN_Y - PNL_BTN_H - 6;   // кнопка «Факты дня» над нижними


void todayYMD(int& y, int& m, int& d) {
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    y = t->tm_year + 1900;
    m = t->tm_mon + 1;
    d = t->tm_mday;
}

long dayIndex(int y, int m, int d) {
    struct tm x = {};
    x.tm_year = y - 1900;
    x.tm_mon = m - 1;
    x.tm_mday = d;
    x.tm_hour = 12;
    return (long)(mktime(&x) / 86400);
}

int weekdayOf(int y, int m, int d) {   // 0 — воскресенье
    struct tm x = {};
    x.tm_year = y - 1900;
    x.tm_mon = m - 1;
    x.tm_mday = d;
    x.tm_hour = 12;
    mktime(&x);
    return x.tm_wday;
}

int firstCol(int y, int m) { return (weekdayOf(y, m, 1) + 6) % 7; }   // 0 — понедельник

void calendarToday() {
    int y, m, d;
    todayYMD(y, m, d);
    cal.view = CV_DAYS;
    cal.year = y;
    cal.month = m;
    cal.sel = d;
    sa.scroll = 0;
}

// Перенос по словам в ширину maxW, не больше maxLines строк; обрезанный хвост — "…"
int wrapText(const char* s, int maxW, char out[][128], int maxLines, FontId f = F_S) {
    useFont(f);
    int n = 0;
    char line[128] = "";
    const char* p = s;
    while (*p && n < maxLines) {
        const char* sp = strchr(p, ' ');
        int wl = sp ? (int)(sp - p) : (int)strlen(p);
        char cand[128];
        if (line[0]) snprintf(cand, sizeof(cand), "%s %.*s", line, wl, p);
        else snprintf(cand, sizeof(cand), "%.*s", wl, p);
        if (!line[0] || tft.textWidth(cand) <= maxW) {
            strlcpy(line, cand, sizeof(line));
            p += wl;
            while (*p == ' ') p++;
        } else {
            strlcpy(out[n++], line, 128);
            line[0] = '\0';
        }
    }
    if (line[0] && n < maxLines) strlcpy(out[n++], line, 128);
    if (*p && n > 0 && strlen(out[n - 1]) + 4 < 128) strcat(out[n - 1], "…");
    return n;
}

// Праздники даты; одинаковые у обеих стран сливаются в одну запись
struct HolidayEntry { const Holiday* h; uint8_t countries; };

int holidayEntries(int y, int m, int d, HolidayEntry* out, int max) {
    const Holiday* hs[6];
    int n = holidaysOn(y, m, d, hs, 6), k = 0;
    bool used[6] = {};
    for (int i = 0; i < n && k < max; i++) {
        if (used[i]) continue;
        out[k] = {hs[i], hs[i]->country};
        for (int j = i + 1; j < n; j++) {
            if (!used[j] && hs[i]->kind == hs[j]->kind && !strcmp(hs[i]->name, hs[j]->name) &&
                !strcmp(hs[i]->about, hs[j]->about)) {
                out[k].countries |= hs[j]->country;
                used[j] = true;
            }
        }
        k++;
    }
    return k;
}

const char* countryName(uint8_t c) {
    return c == (HC_RU | HC_UA) ? "Россия и Украина" : (c == HC_RU ? "Россия" : "Украина");
}

// ---------- прокручиваемый текст панели ----------
// Текст панели (праздники) собирается в строки, а на экран выводится окно из тех, что влезают.
struct PLine { char t[96]; uint16_t c; uint8_t h; FontId f; };
constexpr int PL_MAX = 40;
constexpr int PL_TEXT_W = PNL_IN - 18;   // справа место под стрелки и полосу прокрутки
PLine plines[PL_MAX];
int plCount = 0;

void plAdd(const char* t, uint16_t c, uint8_t h = 22, FontId f = F_S) {
    if (plCount >= PL_MAX) return;
    strlcpy(plines[plCount].t, t, sizeof(plines[0].t));
    plines[plCount].c = c;
    plines[plCount].h = h;
    plines[plCount].f = f;
    plCount++;
}

void plWrap(const char* s, uint16_t c, FontId f = F_S, int w = PL_TEXT_W, uint8_t h = 22) {
    char lines[10][128];
    int n = wrapText(s, w, lines, 10, f);
    for (int i = 0; i < n; i++) plAdd(lines[i], c, h, f);
}

int plHeight() {
    int h = 0;
    for (int i = 0; i < plCount; i++) h += plines[i].h;
    return h;
}

int plMaxScroll() {   // первая строка, с которой хвост целиком помещается в окно
    int h = 0, i = plCount;
    while (i > 0 && h + plines[i - 1].h <= sa.y1 - sa.y0) h += plines[--i].h;
    return i;
}

void drawScrollArea() {
    const int x = sa.x, y0 = sa.y0, y1 = sa.y1;
    int maxScroll = plMaxScroll();
    sa.scroll = constrain(sa.scroll, 0, maxScroll);
    const int bx = sa.right - 9;
    const int rowW = bx - 18 - x;            // строки — до колонки стрелок и полосы прокрутки

    // Каждая строка рисуется вместе с фоном поверх старой — без предварительного стирания
    int y = y0, i = sa.scroll;
    if (sa.center && maxScroll == 0) {
        int top = y0 + (y1 - y0 - plHeight()) / 2;
        if (top > y) tft.fillRect(x, y, rowW, top - y, sa.bg);
        y = top;
    }
    for (; i < plCount && y + plines[i].h <= y1; i++) {
        txtRow(plines[i].t, x, y, rowW, y, plines[i].h, plines[i].f, plines[i].c, sa.bg);
        y += plines[i].h;
    }
    if (y < y1) tft.fillRect(x, y, rowW, y1 - y, sa.bg);
    bool up = sa.scroll > 0, down = i < plCount;
    if (!up && !down) {                      // всё влезло — колонку стрелок очистить
        tft.fillRect(x + rowW, y0, sa.right - 3 - x - rowW, y1 - y0, sa.bg);
        return;
    }

    // полоса прокрутки и стрелки
    int total = 0, before = 0;
    for (int k = 0; k < plCount; k++) {
        total += plines[k].h;
        if (k < sa.scroll) before += plines[k].h;
    }
    const int track = y1 - y0;
    int thumb = max(14, track * track / total);
    int ty = y0 + (track - thumb) * before / max(1, total - track);
    drawScrollbar(bx, y0, track, 3, ty, thumb, sa.bg);
    txt("↑", bx - 4, y0, F_S, up ? C_ACCENT : C_LINE, sa.bg, TR_DATUM);
    txt("↓", bx - 4, y1 - 22, F_S, down ? C_ACCENT : C_LINE, sa.bg, TR_DATUM);
}

// Касание по тексту: верхняя половина — вверх, нижняя — вниз, на страницу
bool scrollTouch(int y) {
    if (y < sa.y0 - 6 || y >= sa.y1 + 4 || plMaxScroll() == 0) return false;
    int page = 0, h = 0;
    for (int i = sa.scroll; i < plCount && h + plines[i].h <= sa.y1 - sa.y0; i++) {
        h += plines[i].h;
        page++;
    }
    int step = max(1, page - 1);
    sa.scroll += (y < (sa.y0 + sa.y1) / 2) ? -step : step;
    drawScrollArea();
    return true;
}

// ---------- шапка ----------
void calButton(int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg, FontId f = F_M) {
    tft.fillRoundRect(x, y, w, h, min(12, h / 2), bg);
    if (!strcmp(label, "◀") || !strcmp(label, "▶")) {
        int cx = x + w / 2, cy = y + h / 2, dx = !strcmp(label, "◀") ? 4 : -4;
        for (int dy : {-7, 7}) tft.drawWideLine(cx + dx, cy + dy, cx - dx, cy, 3, fg, bg);
        return;
    }
    useFont(f);
    if (f == F_M && tft.textWidth(label) > w - 12) {   // длинная надпись ("Сентябрь 2026") — мельче
        f = F_S;
        useFont(f);
    }
    int th = tft.fontHeight();
    txt(label, x + w / 2, y + (h - th) / 2, f, fg, bg, TC_DATUM, 0, false);
}

void drawCalHeader() {
    calButton(CAL_X0, CAL_HDR_Y, CAL_BTN_W, CAL_HDR_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(CAL_X0 + CAL_GW - CAL_BTN_W, CAL_HDR_Y, CAL_BTN_W, CAL_HDR_H, "▶", C_BTN, C_TEXT, F_S);
    char title[32];
    if (cal.view == CV_DAYS) snprintf(title, sizeof(title), "%s %d", monthsNom[cal.month - 1], cal.year);
    else if (cal.view == CV_MONTHS) snprintf(title, sizeof(title), "%d", cal.year);
    else snprintf(title, sizeof(title), "%d – %d", yearBlock(cal.year), min(yearBlock(cal.year) + 11, YEAR_MAX));
    // заголовок — тоже кнопка: дни → месяцы → годы → дни
    calButton(CAL_X0 + CAL_BTN_W + 4, CAL_HDR_Y, CAL_GW - 2 * CAL_BTN_W - 8, CAL_HDR_H, title, C_CARD, C_ACCENT, F_S);
}

// ---------- сетка дней ----------
void drawDaysGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);

    for (int i = 0; i < 7; i++) {
        txt(calDays[i], CAL_X0 + i * CAL_COLW + CAL_COLW / 2, CAL_WD_Y, F_S, i >= 5 ? C_HOLIDAY : C_TEXT2,
            C_BG, TC_DATUM, 0, false);
    }
    tft.drawFastHLine(CAL_X0, CAL_GRID_Y - 6, CAL_GW, C_LINE);

    int col = firstCol(cal.year, cal.month), row = 0;
    int days = getDaysInMonth(cal.month - 1, cal.year);
    for (int d = 1; d <= days; d++) {
        int cx = CAL_X0 + col * CAL_COLW + CAL_COLW / 2;
        int y = CAL_GRID_Y + row * CAL_ROWH;
        int kind = holidayKindOn(cal.year, cal.month, d);
        bool hol = kind >= 0;
        uint16_t hc = kind == HK_PUBLIC ? C_HOLIDAY : C_OBS;
        bool today = (cal.year == ty && cal.month == tm_ && d == td);
        bool sel = (d == cal.sel);

        uint16_t fg = today ? C_BG : hol ? hc : (col >= 5 ? C_HOLIDAY : C_TEXT);
        uint16_t bg = today ? C_ACCENT : col >= 5 ? lerp565(C_CARD, C_HOLIDAY, 22) : C_CARD;
        tft.fillSmoothRoundRect(cx - 15, y + 1, 30, 30, 9, bg, C_BG);
        if (sel && !today) {                           // выбранная дата — рамка
            tft.drawRoundRect(cx - 16, y - 1, 32, 34, 8, C_ACCENT);
            tft.drawRoundRect(cx - 15, y, 30, 32, 7, C_ACCENT);
        }
        char ds[4];
        snprintf(ds, sizeof(ds), "%d", d);
        txt(ds, cx, y + 4, F_S, fg, bg, TC_DATUM, 0, false);
        if (hol) tft.fillCircle(cx, y + 35, 2, hc);   // точка под праздником

        if (++col > 6) {
            col = 0;
            row++;
        }
    }
}

// Рамка выбранного дня: рисуется или стирается (цвет фона) отдельно от числа — без мигания
void dayFrame(int d, uint16_t c) {
    int col = firstCol(cal.year, cal.month) + d - 1;
    int cx = CAL_X0 + (col % 7) * CAL_COLW + CAL_COLW / 2, y = CAL_GRID_Y + (col / 7) * CAL_ROWH;
    tft.drawRoundRect(cx - 16, y - 1, 32, 34, 8, c);
    tft.drawRoundRect(cx - 15, y, 30, 32, 7, c);
}

bool isToday(int y, int m, int d) {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    return y == ty && m == tm_ && d == td;
}

// ---------- сетка месяцев ----------
constexpr int MG_W = CAL_GW / 3, MG_H = 56, MG_Y = 56;

void periodTile(int x, int y, const char* label, bool cur, bool shown) {
    uint16_t bg = cur ? C_ACCENT : C_CARD;
    tft.fillSmoothRoundRect(x + 3, y, MG_W - 6, MG_H, 12, bg, C_BG);
    if (shown && !cur)
        tft.drawSmoothRoundRect(x + 3, y, 12, 10, MG_W - 6, MG_H, C_ACCENT, C_BG);
    txt(label, x + MG_W / 2, y + 11, F_M, cur ? C_BG : C_TEXT, bg, TC_DATUM, 0, false);
}

void drawMonthsGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    for (int i = 0; i < 12; i++) {
        int x = CAL_X0 + (i % 3) * MG_W, y = MG_Y + (i / 3) * (MG_H + 4);
        bool cur = (cal.year == ty && i + 1 == tm_);
        bool shown = (i + 1 == cal.month);
        periodTile(x, y, monthsShortNom[i], cur, shown);
    }
}

// ---------- сетка лет: 12 лет плиткой ----------
void drawYearsGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    const int b = yearBlock(cal.year);
    for (int i = 0; i < 12 && b + i <= YEAR_MAX; i++) {
        int yr = b + i, x = CAL_X0 + (i % 3) * MG_W, y = MG_Y + (i / 3) * (MG_H + 4);
        bool cur = yr == ty, shown = yr == cal.year;
        char ys[6];
        snprintf(ys, sizeof(ys), "%d", yr);
        periodTile(x, y, ys, cur, shown);
    }
}

// ---------- калькулятор дат ----------
// Пиктограмма: листок календаря с песочными часами внутри
void drawCalcIcon() {
    const int x = CALC_X, y = CALC_Y, s = CALC_S;
    tft.fillRoundRect(x, y, s, s, 9, C_BTN);
    drawDetail(DI_DATE, x + s / 2, y + s / 2, C_ACCENT, C_BTN);
}

// Разница двух дат (вторая не раньше первой) в годах, месяцах и днях — как считают люди
void ymdDiff(int y1, int m1, int d1, int y2, int m2, int d2, int& yy, int& mm, int& dd) {
    int months = (y2 - y1) * 12 + (m2 - m1);
    if (d2 < d1) months--;
    if (months < 0) months = 0;
    int ay = y1 + (m1 - 1 + months) / 12, am = (m1 - 1 + months) % 12 + 1;
    int ad = min(d1, getDaysInMonth(am - 1, ay));
    dd = (int)(dayIndex(y2, m2, d2) - dayIndex(ay, am, ad));
    yy = months / 12;
    mm = months % 12;
}

void appendPart(char* out, size_t n, int v, const char* one, const char* few, const char* many) {
    if (!v) return;
    char b[32];
    snprintf(b, sizeof(b), "%s%d %s", out[0] ? " " : "", v, plural(v, one, few, many));
    strlcat(out, b, n);
}

constexpr int CC_X = 50, CC_Y = 30, CC_W = W - 100, CC_H = H - 60;

void drawCalcDialog() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    const long diff = dayIndex(cal.year, cal.month, cal.sel) - dayIndex(ty, tm_, td);
    const long n = labs(diff);
    const int cx = CC_X + CC_W / 2;

    tft.fillScreen(C_BG);
    panel(CC_X, CC_Y, CC_W, CC_H);
    drawDetail(DI_DATE, CC_X + 36, CC_Y + 38, C_ACCENT, C_CARD);

    char b[64];
    snprintf(b, sizeof(b), "%d %s %d", cal.sel, monthsGen[cal.month - 1], cal.year);
    txt(b, cx, CC_Y + 14, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(dayNames[weekdayOf(cal.year, cal.month, cal.sel)], cx, CC_Y + 48, F_S, C_TEXT2, C_CARD, TC_DATUM);
    tft.fillRoundRect(CC_X + 16, CC_Y + 78, CC_W - 32, 72, 12, C_BTN);

    if (diff == 0) {
        txt("Это сегодня", cx, CC_Y + 95, F_T, C_ACCENT, C_BTN, TC_DATUM);
    } else {
        txt(diff > 0 ? "Осталось" : "Прошло", cx, CC_Y + 82, F_S, C_TEXT2, C_BTN, TC_DATUM);
        snprintf(b, sizeof(b), "%ld %s", n, plural(n, "день", "дня", "дней"));
        txt(b, cx, CC_Y + 105, F_T, C_ACCENT, C_BTN, TC_DATUM);

        // те же дни по-человечески: годы, месяцы, дни
        int yy, mm, dd;
        if (diff > 0) ymdDiff(ty, tm_, td, cal.year, cal.month, cal.sel, yy, mm, dd);
        else ymdDiff(cal.year, cal.month, cal.sel, ty, tm_, td, yy, mm, dd);
        int line = CC_Y + 154;
        if (yy || mm) {
            char p[64] = "";
            appendPart(p, sizeof(p), yy, "год", "года", "лет");
            appendPart(p, sizeof(p), mm, "месяц", "месяца", "месяцев");
            appendPart(p, sizeof(p), dd, "день", "дня", "дней");
            txt(p, cx, line, F_S, C_TEXT, C_CARD, TC_DATUM);
            line += 24;
        }
        if (n >= 7) {
            char p[64] = "";
            appendPart(p, sizeof(p), (int)(n / 7), "неделя", "недели", "недель");
            if (n % 7) {
                strlcat(p, " и", sizeof(p));
                appendPart(p, sizeof(p), (int)(n % 7), "день", "дня", "дней");
            }
            txt(p, cx, line, F_S, C_TEXT, C_CARD, TC_DATUM);
            line += 24;
        }
        // будние дни (пн–пт) после начальной даты до конечной включительно
        int sy = diff > 0 ? ty : cal.year, sm = diff > 0 ? tm_ : cal.month, sd = diff > 0 ? td : cal.sel;
        int w0 = weekdayOf(sy, sm, sd);
        long work = n / 7 * 5;
        for (int r = 1; r <= n % 7; r++) {
            int wd = (w0 + r) % 7;
            if (wd != 0 && wd != 6) work++;
        }
        snprintf(b, sizeof(b), "будних %ld, выходных %ld", work, n - work);
        txt(b, cx, line, F_S, C_TEXT2, C_CARD, TC_DATUM);
    }
    txt("коснитесь, чтобы закрыть", cx, CC_Y + CC_H - 28, F_S, C_DIM, C_CARD, TC_DATUM);
}

// ---------- правая панель ----------
// Подробности выбранной даты
// partial = true — панель уже на экране (выбран другой день): перерисовываются только тексты,
// каждый поверх старого вместе с фоном, кнопки и пиктограмма не трогаются — ничего не мигает
void drawDayDetails(bool partial = false) {
    const int x = PNL_X + PNL_PAD;
    int ty, tm_, td;
    todayYMD(ty, tm_, td);

    char dn[4];
    snprintf(dn, sizeof(dn), "%d", cal.sel);
    txt(dn, x, PNL_Y + 10, F_T, C_ACCENT, C_CARD, TL_DATUM, 40);
    char year[8];
    snprintf(year, sizeof(year), "%d", cal.year);
    txt(monthsGen[cal.month - 1], x + 42, PNL_Y + 6, F_S, C_TEXT, C_CARD, TL_DATUM, CALC_X - x - 42);
    txt(year, x + 42, PNL_Y + 29, F_S, C_TEXT2, C_CARD, TL_DATUM, CALC_X - x - 42);
    txt(dayNames[weekdayOf(cal.year, cal.month, cal.sel)], x, PNL_Y + 52, F_S, C_TEXT, C_CARD,
        TL_DATUM, PNL_IN);

    long diff = dayIndex(cal.year, cal.month, cal.sel) - dayIndex(ty, tm_, td);
    char rel[48];
    if (diff == 0) strcpy(rel, "сегодня");
    else if (diff == 1) strcpy(rel, "завтра");
    else if (diff == -1) strcpy(rel, "вчера");
    else if (diff > 0) snprintf(rel, sizeof(rel), "через %ld %s", diff, plural(diff, "день", "дня", "дней"));
    else snprintf(rel, sizeof(rel), "%ld %s назад", -diff, plural(-diff, "день", "дня", "дней"));
    txt(rel, x, PNL_Y + 75, F_S, diff == 0 ? C_ACCENT : C_TEXT2, C_CARD, TL_DATUM, PNL_IN);
    if (!partial) {
        drawCalcIcon();
        tft.drawFastHLine(x, PNL_Y + 101, PNL_IN, C_LINE);
    }

    HolidayEntry e[4];
    int n = holidayEntries(cal.year, cal.month, cal.sel, e, 4);
    plCount = 0;
    if (!n) plAdd("Праздников нет", C_DIM);
    for (int i = 0; i < n; i++) {
        if (i) plAdd("", C_CARD, 10);                       // отступ между праздниками
        plAdd(countryName(e[i].countries), e[i].h->kind == HK_PUBLIC ? C_HOLIDAY : C_OBS);
        plWrap(e[i].h->name, C_TEXT);
        plWrap(e[i].h->about, C_TEXT2);
    }
    sa.x = PNL_X + PNL_PAD;
    sa.right = PNL_X + PNL_W;
    sa.bg = C_CARD;
    sa.center = false;
    sa.y0 = PNL_HOL_Y;
    sa.y1 = PNL_FACTS_Y - 6;
    sa.scroll = partial ? 0 : sa.scroll;
    drawScrollArea();
    if (!partial) calButton(x, PNL_FACTS_Y, PNL_IN, PNL_BTN_H, "Факты дня  →", C_BTN, C_ACCENT, F_S);
}

// Список праздников показываемого месяца (когда дата не выбрана): по строке на праздник
void drawMonthHolidays() {
    const int x = PNL_X + PNL_PAD;
    txt("Праздники", x, PNL_Y + 10, F_T, C_TEXT, C_CARD);
    char sub[40];
    snprintf(sub, sizeof(sub), "%s %d", monthsNom[cal.month - 1], cal.year);
    txt(sub, x, PNL_Y + 50, F_S, C_TEXT2, C_CARD);
    tft.drawFastHLine(x, PNL_Y + 80, PNL_IN, C_LINE);

    plCount = 0;
    int days = getDaysInMonth(cal.month - 1, cal.year);
    for (int d = 1; d <= days; d++) {
        HolidayEntry e[4];
        int n = holidayEntries(cal.year, cal.month, d, e, 4);
        for (int i = 0; i < n; i++) {
            if (plCount) plAdd("", C_CARD, 8);
            char head[64];
            snprintf(head, sizeof(head), "%d %s · %s", d, monthsShort[cal.month - 1],
                     e[i].countries == (HC_RU | HC_UA) ? "РФ и Украина" : countryName(e[i].countries));
            plWrap(head, e[i].h->kind == HK_PUBLIC ? C_HOLIDAY : C_OBS);
            plWrap(e[i].h->name, C_TEXT);
        }
    }
    if (!plCount) plAdd("в этом месяце нет", C_DIM);
    sa.x = PNL_X + PNL_PAD;
    sa.right = PNL_X + PNL_W;
    sa.bg = C_CARD;
    sa.center = false;
    sa.y0 = PNL_Y + 90;
    sa.y1 = PNL_BTN_Y - 6;
    drawScrollArea();
}

void drawCalPanel() {
    panel(PNL_X, PNL_Y, PNL_W, PNL_H);
    if (cal.view != CV_DAYS) {
        const bool months = cal.view == CV_MONTHS;
        const int mid = PNL_X + PNL_W / 2;
        drawDetail(DI_DATE, mid, 54, C_ACCENT, C_CARD);
        txt("Выберите", mid, 82, F_M, C_TEXT, C_CARD, TC_DATUM);
        txt(months ? "месяц" : "год", mid, 114, F_T, C_ACCENT, C_CARD, TC_DATUM);
        txt(months ? "Нажмите на год" : "Стрелки листают", mid, 178, F_S, C_TEXT2, C_CARD, TC_DATUM);
        txt(months ? "для выбора года" : "по 12 лет", mid, 202, F_S, C_TEXT2, C_CARD, TC_DATUM);
    } else if (cal.sel) {
        drawDayDetails();
    } else {
        drawMonthHolidays();
    }
    const int bw = (PNL_IN - 8) / 2;
    calButton(PNL_X + PNL_PAD, PNL_BTN_Y, bw, PNL_BTN_H, "Сегодня", C_BTN, C_TEXT, F_S);
    calButton(PNL_X + PNL_PAD + bw + 8, PNL_BTN_Y, bw, PNL_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawCalendar(struct tm* t, bool full) {
    if (!full && t->tm_mday == cal.drawnDay) return;   // сама по себе — только в полночь
    cal.drawnDay = t->tm_mday;
    tft.fillScreen(C_BG);
    drawCalHeader();
    if (cal.view == CV_DAYS) drawDaysGrid();
    else if (cal.view == CV_MONTHS) drawMonthsGrid();
    else drawYearsGrid();
    drawCalPanel();
    if (cal.calc) drawCalcDialog();
}

void openCalendar() {
    calOpen = true;
    cal.calc = false;
    calendarToday();
    drawCurrent(true);
}

void closeCalendar() {
    calOpen = false;
    cal.calc = false;
    current = homeScreen();
    drawCurrent(true);
}

void calShift(int months) {
    int m = cal.year * 12 + (cal.month - 1) + months;
    if (m / 12 < YEAR_MIN || m / 12 > YEAR_MAX) return;
    cal.year = m / 12;
    cal.month = m % 12 + 1;
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    cal.sel = (cal.year == ty && cal.month == tm_) ? td : 0;   // в текущем месяце — сегодня
    sa.scroll = 0;
}

// ---------------------------------------------------------------------
//  Карточка дня на весь экран: наши праздники + факты из Википедии (через сервер).
//  Открывается из панели календаря. Крупный шрифт, листание касанием текста.
// ---------------------------------------------------------------------
enum DvKind : uint8_t { DK_HEAD, DK_TEXT, DK_TEXT2, DK_HOL, DK_OBS, DK_YEAR, DK_GAP, DK_NOTE };

struct DvLine { uint16_t off; uint8_t len; uint8_t kind; };

constexpr int DV_BUF = 6144;          // текст дня (сервер отдаёт до ~4,6 КБ) + наши праздники
constexpr int DV_LINES = 260;
constexpr int DV_X = 16, DV_Y0 = 58, DV_Y1 = 266, DV_RIGHT = W - 6;
constexpr int DV_TEXT_W = DV_RIGHT - 18 - DV_X;      // справа — полоса прокрутки
constexpr int DV_BTN_Y = 272, DV_BTN_H = 42;

struct DayView {
    bool open = false;
    char* buf = nullptr;              // malloc при открытии, free при закрытии
    int used = 0;
    DvLine* lines = nullptr;
    int count = 0;
    int scroll = 0;                   // первая видимая строка
    bool loaded = false;              // факты с сервера получены
    char err[48] = "";
} dv;

uint8_t dvHeight(uint8_t k) {
    switch (k) {
        case DK_HEAD: return 40;      // заголовок раздела с отступом сверху
        case DK_GAP:  return 10;
        case DK_NOTE: return 30;
        default:      return 34;      // F_M, высота 33
    }
}
FontId dvFont(uint8_t k) { return (k == DK_HEAD || k == DK_NOTE) ? F_S : F_M; }

void dvAddLine(int off, int len, uint8_t kind) {
    if (dv.count >= DV_LINES) return;
    dv.lines[dv.count++] = {(uint16_t)off, (uint8_t)min(len, 255), kind};
}

// Кусок буфера → строка для вывода/замера
void dvCopy(const DvLine& l, char* out, size_t n) {
    size_t k = min((size_t)l.len, n - 1);
    memcpy(out, dv.buf + l.off, k);
    out[k] = '\0';
}

int dvWidth(int off, int len) {
    char tmp[260];
    int k = min(len, 259);
    memcpy(tmp, dv.buf + off, k);
    tmp[k] = '\0';
    return tmp[0] ? tft.textWidth(tmp) : 0;
}

// Перенос по словам: строки ссылаются на текст в буфере, ничего не копируется.
// Первая строка — kind1 (например, с годом), продолжения — kindN.
void dvWrap(int off, int len, uint8_t kind1, uint8_t kindN) {
    useFont(dvFont(kind1));
    const int end = off + len;
    int ls = off;                     // начало текущей строки
    bool first = true;
    while (ls < end) {
        while (ls < end && dv.buf[ls] == ' ') ls++;
        if (ls >= end) break;
        int le = ls, p = ls;          // le — конец того, что уже влезло
        while (p < end) {
            int we = p;
            while (we < end && dv.buf[we] != ' ') we++;
            if (le > ls && dvWidth(ls, we - ls) > DV_TEXT_W) break;
            le = we;
            p = we;
            while (p < end && dv.buf[p] == ' ') p++;
            if (le - ls > 200) break;
        }
        if (le == ls) le = min(end, ls + 60);   // слово длиннее строки — режем как есть
        dvAddLine(ls, le - ls, first ? kind1 : kindN);
        first = false;
        ls = le;
    }
}

// Добавить строку в буфер и перенести её на экранные строки
void dvPara(const char* s, uint8_t kind1, uint8_t kindN = 255) {
    int len = strlen(s);
    if (!len || dv.used + len + 1 > DV_BUF) return;
    int off = dv.used;
    memcpy(dv.buf + off, s, len);
    dv.used += len + 1;
    dv.buf[off + len] = '\n';
    dvWrap(off, len, kind1, kindN == 255 ? kind1 : kindN);
}

bool dvIsYearItem(const char* p, const char* end) {   // «1961 — …»
    const char* q = p;
    while (q < end && isdigit((unsigned char)*q)) q++;
    return q > p && q - p <= 4 && end - q > 4 && !strncmp(q, " — ", 5);
}

// Факты дня с сервера: текст «# Раздел» / пункты — прямо в буфер
bool dvFetch(int m, int d) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(dv.err, "Нет Wi-Fi", sizeof(dv.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(15000);           // первый запрос дня сервер ходит в Википедию
    http.useHTTP10(true);
    char path[48];
    snprintf(path, sizeof(path), "/api/v1/day?m=%d&d=%d&fmt=txt", m, d);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        strlcpy(dv.err, "Неверный адрес", sizeof(dv.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code == 404) strlcpy(dv.err, "Обновите сервер", sizeof(dv.err));
        else if (code < 0) strlcpy(dv.err, "Сервер недоступен", sizeof(dv.err));
        else snprintf(dv.err, sizeof(dv.err), "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    const int start = dv.used;
    WiFiClient& s = http.getStream();
    unsigned long t0 = millis();
    while (dv.used < DV_BUF - 1 && millis() - t0 < 15000) {
        int a = s.available();
        if (a > 0) {
            dv.used += s.readBytes(dv.buf + dv.used, min(a, DV_BUF - 1 - dv.used));
            t0 = millis();
        } else if (!s.connected()) {
            break;
        } else {
            service();
        }
    }
    http.end();

    // Разбор по строкам
    int p = start;
    const int end = dv.used;
    while (p < end) {
        int e = p;
        while (e < end && dv.buf[e] != '\n') e++;
        int len = e - p;
        if (len && dv.buf[e - 1] == '\r') len--;
        if (len > 0) {
            const char* s0 = dv.buf + p;
            if (*s0 == '!') {                                  // сервер: ошибка
                int k = min(len - 1, (int)sizeof(dv.err) - 1);
                memcpy(dv.err, s0 + 1, k);
                dv.err[k] = '\0';
            } else if (len > 2 && s0[0] == '#' && s0[1] == ' ') {
                dvWrap(p + 2, len - 2, DK_HEAD, DK_HEAD);
            } else {
                if (dv.count && dv.lines[dv.count - 1].kind != DK_HEAD) dvAddLine(p, 0, DK_GAP);
                dvWrap(p, len, dvIsYearItem(s0, s0 + len) ? DK_YEAR : DK_TEXT, DK_TEXT);
            }
        }
        p = e + 1;
    }
    return !dv.err[0];
}

void dvBuild() {
    dv.used = dv.count = dv.scroll = 0;
    dv.err[0] = '\0';
    HolidayEntry e[4];
    int n = holidayEntries(cal.year, cal.month, cal.sel, e, 4);
    if (n) {
        dvPara("Праздники", DK_HEAD);
        for (int i = 0; i < n; i++) {
            if (i) dvAddLine(0, 0, DK_GAP);
            char head[96];
            snprintf(head, sizeof(head), "%s · %s", e[i].h->name, countryName(e[i].countries));
            dvPara(head, e[i].h->kind == HK_PUBLIC ? DK_HOL : DK_OBS);
            if (e[i].h->about && e[i].h->about[0]) dvPara(e[i].h->about, DK_TEXT2);
        }
    }
    dv.loaded = dvFetch(cal.month, cal.sel);
    if (!dv.loaded) {
        char note[96];
        snprintf(note, sizeof(note), "Факты дня недоступны: %s", dv.err);
        if (dv.count) dvAddLine(0, 0, DK_GAP);
        dvPara(note, DK_NOTE);
    }
    dvAddLine(0, 0, DK_GAP);          // запас снизу: последняя строка не прилипает к кнопкам
    dvAddLine(0, 0, DK_GAP);
}

int dvMaxScroll() {
    int h = 0, i = dv.count;
    while (i > 0 && h + dvHeight(dv.lines[i - 1].kind) <= DV_Y1 - DV_Y0) h += dvHeight(dv.lines[--i].kind);
    return i;
}

constexpr int DV_ROW_W = DV_RIGHT - 9 - DV_X;   // ширина строки — до полосы прокрутки

// Строка карточки дня целиком, включая фон: старый текст под ней заменяется сразу, без стирания
void drawDvLine(const DvLine& l, int y) {
    const int h = dvHeight(l.kind);
    if (l.kind == DK_GAP || !l.len) {
        tft.fillRect(DV_X, y, DV_ROW_W, h, C_BG);
        return;
    }
    char t[260];
    dvCopy(l, t, sizeof(t));
    switch (l.kind) {
        case DK_HEAD:  txtRow(t, DV_X, y + 12, DV_ROW_W, y, h, F_S, C_ACCENT, C_BG); break;
        case DK_NOTE:  txtRow(t, DV_X, y + 2, DV_ROW_W, y, h, F_S, C_WARN, C_BG); break;
        case DK_TEXT2: txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_TEXT2, C_BG); break;
        case DK_HOL:   txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_HOLIDAY, C_BG); break;
        case DK_OBS:   txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_OBS, C_BG); break;
        case DK_YEAR: {                                  // год — акцентом, остальное обычным
            char* dash = strstr(t, " — ");
            if (dash) {
                *dash = '\0';
                useFont(F_M);
                int w = tft.textWidth(t);
                txtRow(t, DV_X, y, w, y, h, F_M, C_ACCENT, C_BG);
                *dash = ' ';
                txtRow(dash, DV_X + w, y, DV_ROW_W - w, y, h, F_M, C_TEXT, C_BG);
                break;
            }
            [[fallthrough]];
        }
        default:       txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_TEXT, C_BG); break;
    }
}

void drawDvText() {
    int maxScroll = dvMaxScroll();
    dv.scroll = constrain(dv.scroll, 0, maxScroll);
    // Строки рисуются поверх старых вместе с фоном — окно заранее не стирается, листание без мигания
    int y = DV_Y0, i = dv.scroll;
    for (; i < dv.count && y + dvHeight(dv.lines[i].kind) <= DV_Y1; i++) {
        drawDvLine(dv.lines[i], y);
        y += dvHeight(dv.lines[i].kind);
    }
    if (y < DV_Y1 + 2) tft.fillRect(DV_X, y, DV_ROW_W, DV_Y1 + 2 - y, C_BG);   // хвост окна
    bool up = dv.scroll > 0, down = i < dv.count;
    if (!up && !down) {                                   // всё влезло — полосу прокрутки убрать
        tft.fillRect(DV_RIGHT - 5, DV_Y0, 4, DV_Y1 - DV_Y0, C_BG);
        return;
    }
    int total = 0, before = 0;
    for (int k = 0; k < dv.count; k++) {
        total += dvHeight(dv.lines[k].kind);
        if (k < dv.scroll) before += dvHeight(dv.lines[k].kind);
    }
    const int bx = DV_RIGHT - 5, track = DV_Y1 - DV_Y0;
    int thumb = max(18, track * track / max(1, total));
    int ty = DV_Y0 + (track - thumb) * before / max(1, total - track);
    drawScrollbar(bx, DV_Y0, track, 4, ty, thumb, C_BG);
}

// Шапка: каждый кусок рисуется поверх старого вместе с фоном (без стирания) — при смене
// дня кнопками ◀ ▶ шапка не мигает. loading — справа «загрузка…» вместо «Википедия».
constexpr int DV_SRC_W = 110;         // место справа под «Википедия» / «загрузка…»

void drawDvHeader(bool loading = false) {
    char dn[32];
    snprintf(dn, sizeof(dn), "%d %s", cal.sel, monthsGen[cal.month - 1]);
    tft.fillRect(0, 0, W, DV_Y0 - 6, C_BG);
    drawTitle(dn);
    int w = tft.textWidth(dn);
    char sub[40];
    snprintf(sub, sizeof(sub), "%s, %d", dayNames[weekdayOf(cal.year, cal.month, cal.sel)], cal.year);
    const int sx = 30 + w + 12;
    useFont(F_S);
    if (tft.textWidth(sub) > W - 16 - DV_SRC_W - sx)
        snprintf(sub, sizeof(sub), "%s, %d", calDays[(firstCol(cal.year, cal.month) + cal.sel - 1) % 7], cal.year);
    txt(sub, sx, 15, F_S, C_TEXT2);
    txt(loading ? "загрузка…" : (dv.loaded ? "Википедия" : ""), W - 16, 15, F_S, loading ? C_TEXT2 : C_DIM,
        C_BG, TR_DATUM, DV_SRC_W);
    tft.drawFastHLine(DV_X, DV_Y0 - 6, W - 2 * DV_X, C_LINE);
}

void drawDvButtons() {
    calButton(16, DV_BTN_Y, 72, DV_BTN_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(96, DV_BTN_Y, 72, DV_BTN_H, "▶", C_BTN, C_TEXT, F_S);
    calButton(W - 16 - 150, DV_BTN_Y, 150, DV_BTN_H, "← Календарь", C_ACCENT, C_BG, F_S);
}

void drawDayView() {
    tft.fillScreen(C_BG);
    drawDvHeader();
    drawDvText();
    drawDvButtons();
}

// Свайп как на телефоне: текст едет за пальцем построчно, после отпускания — по инерции.
// dy > 0 — палец вниз: текст вниз, показываются строки выше.
struct DvSwipe {
    bool down = false, dragged = false;
    bool ignore = false;              // палец сдвинулся с кнопки
    int x0 = 0, y0 = 0, lastY = 0;
    int acc = 0;                      // накопленный сдвиг пальца, ещё не превращённый в строки
    unsigned long lastSeen = 0, lastMove = 0;
    float vel = 0;                    // px/мс, для инерции
    unsigned long flingT = 0;
} dsw;

constexpr int DV_DRAG_START = 10;     // px — с какого сдвига касание считается свайпом
constexpr unsigned long DV_RELEASE_MS = 90;   // столько без касания — палец убран

// Собрать текст выбранного дня и показать. first — карточка только открывается (экран
// пустой); иначе (◀ ▶) старый текст остаётся до прихода нового и заменяется построчно.
void dvLoad(bool first = false) {
    dv.loaded = false;
    if (first) {
        tft.fillScreen(C_BG);
        drawDvHeader(true);
        txt("Загружаю…", CX, (DV_Y0 + DV_Y1) / 2 - 12, F_M, C_TEXT2, C_BG, TC_DATUM);
        drawDvButtons();
    } else {
        drawDvHeader(true);
    }
    dvBuild();
    if (first) {
        tft.fillRect(0, DV_Y0 - 4, W, DV_Y1 - DV_Y0 + 6, C_BG);   // убрать «Загружаю…»
    }
    drawDvHeader();
    drawDvText();
}

void openDayView() {
    if (!cal.sel) return;
    if (!dv.buf) dv.buf = (char*)malloc(DV_BUF);
    if (!dv.lines) dv.lines = (DvLine*)malloc(sizeof(DvLine) * DV_LINES);
    if (!dv.buf || !dv.lines) {       // памяти не хватило — остаёмся в календаре
        free(dv.buf);
        free(dv.lines);
        dv.buf = nullptr;
        dv.lines = nullptr;
        return;
    }
    dv.open = true;
    dsw = DvSwipe();
    dvLoad(true);
}

void freeDayView() {
    dv.open = false;
    free(dv.buf);
    free(dv.lines);
    dv.buf = nullptr;
    dv.lines = nullptr;
    dv.count = dv.used = 0;
}

void closeDayView() {                 // назад в календарь
    freeDayView();
    sa.scroll = 0;
    drawCurrent(true);
}

void dvShiftDay(int delta) {
    int y = cal.year, m = cal.month, d = cal.sel + delta;
    if (d < 1) {
        if (--m < 1) { m = 12; y--; }
        d = getDaysInMonth(m - 1, y);
    } else if (d > getDaysInMonth(m - 1, y)) {
        d = 1;
        if (++m > 12) { m = 1; y++; }
    }
    if (y < 1970 || y > 2099) return;
    cal.year = y;
    cal.month = m;
    cal.sel = d;
    dvLoad();
}

// Касание без сдвига: кнопки внизу; по тексту — страница вверх/вниз (верхняя/нижняя половина)
void dayViewTap(int x, int y) {
    if (y >= DV_BTN_Y - 6) {
        if (x >= W - 16 - 150 - 6) closeDayView();
        else if (x < 92) dvShiftDay(-1);
        else if (x < 176) dvShiftDay(1);
        return;
    }
    if (y < DV_Y0 - 10) return;
    int maxScroll = dvMaxScroll();
    if (!maxScroll) return;
    int page = 0, h = 0;              // строк на экране
    for (int i = dv.scroll; i < dv.count && h + dvHeight(dv.lines[i].kind) <= DV_Y1 - DV_Y0; i++) {
        h += dvHeight(dv.lines[i].kind);
        page++;
    }
    int step = max(1, page - 1);      // одна строка остаётся для связности
    int ns = constrain(dv.scroll + ((y < (DV_Y0 + DV_Y1) / 2) ? -step : step), 0, maxScroll);
    if (ns == dv.scroll) return;
    dv.scroll = ns;
    drawDvText();
}

// Сдвинуть текст на px пикселей (накопительно); true — что-то перерисовали
bool dvScrollBy(int px) {
    dsw.acc += px;
    int maxScroll = dvMaxScroll(), s0 = dv.scroll;
    while (dsw.acc < 0 && dv.scroll < maxScroll) {          // палец вверх — к новым строкам
        int h = dvHeight(dv.lines[dv.scroll].kind);
        if (-dsw.acc < h) break;
        dsw.acc += h;
        dv.scroll++;
    }
    while (dsw.acc > 0 && dv.scroll > 0) {                  // палец вниз — к прежним
        int h = dvHeight(dv.lines[dv.scroll - 1].kind);
        if (dsw.acc < h) break;
        dsw.acc -= h;
        dv.scroll--;
    }
    if ((dv.scroll == 0 && dsw.acc > 0) || (dv.scroll == maxScroll && dsw.acc < 0)) dsw.acc = 0;   // упёрлись
    if (dv.scroll == s0) return false;
    drawDvText();
    return true;
}

// Вызывается из loop() каждый проход, пока открыта карточка дня; true — было касание
bool dayViewPoll() {
    uint16_t x = 0, y = 0;
    bool t = tft.getTouch(&x, &y);
    unsigned long now = millis();
    if (t) {
        dsw.lastSeen = now;
        if (!dsw.down) {                                    // палец коснулся
            dsw = DvSwipe();
            dsw.down = true;
            dsw.x0 = x;
            dsw.y0 = dsw.lastY = y;
            dsw.lastSeen = dsw.lastMove = now;
            return true;
        }
        if (dsw.y0 >= DV_BTN_Y - 6 && (abs(int(x) - dsw.x0) > 18 || abs(int(y) - dsw.y0) > 18))
            dsw.ignore = true;
        if (dsw.ignore) return true;
        if (!dsw.dragged && dsw.y0 >= DV_Y0 - 10 && dsw.y0 < DV_BTN_Y - 6 && abs((int)y - dsw.y0) > DV_DRAG_START) {
            dsw.dragged = true;
            dsw.lastY = y;
            dsw.lastMove = now;
        }
        if (dsw.dragged && y != dsw.lastY) {
            int dy = (int)y - dsw.lastY;
            unsigned long dt = max(1UL, now - dsw.lastMove);
            dsw.vel = dsw.vel * 0.4f + 0.6f * (float)dy / dt;      // сглаженная скорость пальца
            dsw.lastY = y;
            dsw.lastMove = now;
            dvScrollBy(dy);
        }
        return true;
    }
    if (dsw.down && now - dsw.lastSeen > DV_RELEASE_MS) {    // палец убран
        dsw.down = false;
        if (dsw.ignore) {
            dsw.ignore = false;
        } else if (!dsw.dragged) {
            dayViewTap(dsw.x0, dsw.y0);
        } else if (now - dsw.lastMove < 120 && fabsf(dsw.vel) > 0.25f) {
            dsw.flingT = now;                               // бросок — докрутить по инерции
        } else {
            dsw.vel = 0;
        }
        return true;
    }
    if (!dsw.down && dsw.flingT && dv.open) {               // инерция: скорость гаснет
        unsigned long dt = now - dsw.flingT;
        if (dt < 16) return false;
        dsw.flingT = now;
        dsw.vel *= powf(0.94f, dt / 16.0f);
        int px = (int)(dsw.vel * dt);
        if (fabsf(dsw.vel) < 0.05f || (px && !dvScrollBy(px) && dsw.acc == 0)) {
            dsw.flingT = 0;
            dsw.vel = 0;
            dsw.acc = 0;
        }
        return true;
    }
    return false;
}

// Индекс плитки месяца или года. Зазоры и пустые клетки последнего блока неактивны.
int periodIndex(int x, int y) {
    x -= CAL_X0;
    y -= MG_Y;
    if (x < 0 || x >= 3 * MG_W || y < 0 || y >= 4 * (MG_H + 4)) return -1;
    if (x % MG_W < 3 || x % MG_W >= MG_W - 3 || y % (MG_H + 4) >= MG_H) return -1;
    int i = y / (MG_H + 4) * 3 + x / MG_W;
    return cal.view == CV_YEARS && yearBlock(cal.year) + i > YEAR_MAX ? -1 : i;
}

void calendarTouch(int x, int y) {
    if (cal.calc) {                       // калькулятор дат: любое касание закрывает
        cal.calc = false;
        drawCurrent(true);
        return;
    }
    // Кнопки панели
    if (x >= PNL_X) {
        bool day = cal.view == CV_DAYS && cal.sel;
        if (day && x >= CALC_X - 8 && y < CALC_Y + CALC_S + 8) {
            cal.calc = true;              // пиктограмма калькулятора — сколько дней до даты
            drawCalcDialog();
            return;
        }
        if (day && ((y >= PNL_FACTS_Y - 4 && y < PNL_FACTS_Y + PNL_BTN_H + 2) || y < PNL_Y + 101)) {
            return openDayView();         // кнопка «Факты дня» или шапка с датой — на весь экран
        }
        if (cal.view == CV_DAYS && scrollTouch(y)) return;
        if (y >= PNL_BTN_Y - 4 && y < PNL_BTN_Y + PNL_BTN_H + 4) {
            if (x < PNL_X + PNL_W / 2) calendarToday();
            else return closeCalendar();
            drawCurrent(true);
        }
        return;
    }
    // Шапка: ◀ заголовок ▶
    if (y < CAL_HDR_Y + CAL_HDR_H + 6) {
        int step = cal.view == CV_DAYS ? 1 : (cal.view == CV_MONTHS ? 12 : 144);
        if (x < CAL_X0 + CAL_BTN_W + 4) calShift(-step);
        else if (x > CAL_X0 + CAL_GW - CAL_BTN_W - 4) calShift(step);
        else cal.view = cal.view == CV_DAYS ? CV_MONTHS : (cal.view == CV_MONTHS ? CV_YEARS : CV_DAYS);
        drawCurrent(true);
        return;
    }
    if (cal.view != CV_DAYS) {
        int i = periodIndex(x, y);
        if (i < 0) return;
        if (cal.view == CV_YEARS) {
            cal.year = yearBlock(cal.year) + i;
            cal.view = CV_MONTHS;
        } else {
            cal.month = i + 1;
            cal.view = CV_DAYS;
            calShift(0);
        }
        drawCurrent(true);
        return;
    }
    // Выбор дня
    if (y >= CAL_GRID_Y && x >= CAL_X0 && x < CAL_X0 + CAL_GW) {
        int col = (x - CAL_X0) / CAL_COLW, row = (y - CAL_GRID_Y) / CAL_ROWH;
        int d = row * 7 + col - firstCol(cal.year, cal.month) + 1;
        if (row < 6 && d >= 1 && d <= getDaysInMonth(cal.month - 1, cal.year) && d != cal.sel) {
            int old = cal.sel;
            cal.sel = d;
            sa.scroll = 0;
            if (!old) return drawCurrent(true);           // панель была со списком месяца — целиком
            // Только рамка и тексты панели: сетка и кнопки остаются на месте
            if (!isToday(cal.year, cal.month, old)) dayFrame(old, C_BG);
            if (!isToday(cal.year, cal.month, d)) dayFrame(d, C_ACCENT);
            drawDayDetails(true);
        }
    }
}

// =====================================================================
//  Экраны данных: общие элементы
// =====================================================================
// Текст на карточке со сменой значения: сначала очищаем место, потом рисуем сглаженно.
// Так соседние строки не затираются фоном ячейки шрифта.
void txtOn(const char* s, int x, int y, int w, int h, FontId f, uint16_t fg, uint16_t bg = C_CARD,
           uint8_t datum = TL_DATUM) {
    if (drawnAlready(x, y, hashMix(hashMix(hashStr(s), fg), (bg << 8) ^ f))) return;   // не изменилось
    int cx = datum == TR_DATUM ? x - w : x;
    tft.fillRect(cx, y, w, h, bg);
    txt(s, x, y, f, fg, bg, datum, 0, false);
}

// "Пилюля": скруглённая плашка с текстом и, если arrow != 0, треугольником ▲/▼ слева.
// x — правый край (по умолчанию) или левый (left = true); clearW — сколько места очистить.
void pill(int x, int y, const char* t, uint16_t fg, uint16_t bg, int clearW, int arrow = 0, bool left = false) {
    if (drawnAlready(x, y, hashMix(hashMix(hashMix(hashStr(t), fg), bg), arrow + 2))) return;
    tft.fillRect(left ? x : x - clearW, y, clearW, 24, C_CARD);
    if (!*t) return;
    useFont(F_S);
    int tw = tft.textWidth(t);
    int w = tw + 16 + (arrow ? 12 : 0);
    int x0 = left ? x : x - w;
    tft.fillRoundRect(x0, y, w, 24, 12, bg);
    int tx = x0 + 8;
    if (arrow > 0) tft.fillTriangle(tx, y + 16, tx + 8, y + 16, tx + 4, y + 8, fg);
    if (arrow < 0) tft.fillTriangle(tx, y + 8, tx + 8, y + 8, tx + 4, y + 16, fg);
    if (arrow) tx += 12;
    txt(t, tx, y + 1, F_S, fg, bg, TL_DATUM, 0, false);
}

int signOf(float v) { return v > 0.005f ? 1 : (v < -0.005f ? -1 : 0); }

void pillColors(int sign, bool dim, uint16_t& fg, uint16_t& bg) {
    fg = dim ? C_DIM : (sign > 0 ? C_GOOD : (sign < 0 ? C_BAD : C_TEXT2));
    bg = (dim || !sign) ? C_LINE : lerp565(C_CARD, fg, 56);
}

// Изменение в процентах: ▲ 0,46% на зелёном, ▼ 0,13% на красном
void changePill(int xr, int y, const Quote& q, bool dim, int clearW = 84) {
    if (!q.has) return pill(xr, y, "", 0, 0, clearW);
    char num[16], t[24];
    fmtNum(num, sizeof(num), fabs(q.pct), 2);
    snprintf(t, sizeof(t), "%s%%", num);
    uint16_t fg, bg;
    pillColors(signOf(q.pct), dim, fg, bg);
    pill(xr, y, t, fg, bg, clearW, signOf(q.pct));
}

void drawScreenHeader(const char* title, const char* right) {
    drawTitle(title);
    if (right) txt(right, W - 16, 15, F_S, C_TEXT2, C_BG, TR_DATUM);
}

// =====================================================================
//  Экран 3: курсы ЦБ — три карточки валют и кросс-курсы
// =====================================================================
struct CurrencyCard { const char* name; const char* code; const char* sym; uint16_t color; const Quote* q; };

void drawRates(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    const CurrencyCard cards[] = {
        {"Доллар", "USD", "$", RGB(46, 160, 90), &M.usd},
        {"Евро", "EUR", "€", RGB(60, 120, 220), &M.eur},
        {"Юань", "CNY", "¥", RGB(225, 70, 70), &M.cny},
    };
    const int cw = 148, ch = 118, cy = 52, xs[3] = {12, 166, 320};
    const int xy = 178, xh = 82;   // карточка кросс-курсов

    if (full) {
        drawChrome();
        drawScreenHeader("Курсы ЦБ", "рублей за единицу");
        for (int i = 0; i < 3; i++) {
            int x = xs[i];
            panel(x, cy, cw, ch);
            tft.fillSmoothCircle(x + 26, cy + 26, 15, cards[i].color, C_CARD);
            useFont(F_M);
            txt(cards[i].sym, x + 26, cy + 26 - tft.fontHeight() / 2 + 1, F_M, 0xFFFF, cards[i].color, TC_DATUM, 0, false);
            txt(cards[i].name, x + 50, cy + 8, F_S, C_TEXT, C_CARD);
            txt(cards[i].code, x + 50, cy + 28, F_S, C_TEXT2, C_CARD);
        }
        panel(12, xy, W - 24, xh);
        tft.drawFastVLine(CX, xy + 12, xh - 24, C_LINE);
        txt("EUR / USD", 28, xy + 10, F_S, C_TEXT2, C_CARD);
        txt("USD / CNY", CX + 16, xy + 10, F_S, C_TEXT2, C_CARD);
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool stale = isStale(M.ratesS, STALE_RATES_SEC);
    for (int i = 0; i < 3; i++) {
        int x = xs[i];
        const Quote& q = *cards[i].q;
        char v[24] = "—", ch_[24] = "";
        if (q.has) fmtNum(v, sizeof(v), q.val, 2);
        txtOn(v, x + 14, cy + 50, cw - 28, 40, F_T, stale ? C_DIM : C_TEXT);
        useFont(F_T);
        int vw = tft.textWidth(v);
        if (q.has) txt("₽", x + 14 + vw + 5, cy + 50 + 11, F_S, C_TEXT2, C_CARD, TL_DATUM, 0, false);
        // изменение за день в рублях: ▲ 0,37 ₽
        char cp[24] = "";
        if (q.has) {
            fmtNum(ch_, sizeof(ch_), fabs(q.chg), 2);
            snprintf(cp, sizeof(cp), "%s ₽", ch_);
        }
        uint16_t fg, bg;
        pillColors(signOf(q.chg), stale, fg, bg);
        pill(x + 14, cy + 86, cp, fg, bg, cw - 28, signOf(q.chg), true);
    }

    const Quote* cross[2] = {&M.eurUsd, &M.usdCny};
    for (int i = 0; i < 2; i++) {
        int x = i == 0 ? 28 : CX + 16, xr = i == 0 ? CX - 14 : W - 26;
        char v[24] = "—";
        if (cross[i]->has) fmtNum(v, sizeof(v), cross[i]->val, 4);
        txtOn(v, x, xy + 36, 120, 34, F_M, stale ? C_DIM : C_TEXT);
        changePill(xr, xy + 40, *cross[i], stale, 84);
    }
    drawFooter(M.ratesS, STALE_RATES_SEC);
}

// =====================================================================
//  Экран 4: рынки — две карточки: сырьё и криптовалюта
// =====================================================================
struct MarketRow { const char* name; uint16_t dot; const Quote* q; };

void drawMarketCard(int x, int y, const MarketRow* rows, bool full, bool dim) {
    const int w = 224, rowH = 48, top = y + 10;
    if (full) {
        panel(x, y, w, 202);
        for (int i = 0; i < 4; i++) {
            int ry = top + i * rowH;
            if (i) tft.drawFastHLine(x + 12, ry - 2, w - 24, C_LINE);
            tft.fillRoundRect(x + 13, ry + 4, 6, 14, 3, rows[i].dot);
            txt(rows[i].name, x + 28, ry, F_S, C_TEXT2, C_CARD);
        }
    }
    for (int i = 0; i < 4; i++) {
        int ry = top + i * rowH;
        const Quote& q = *rows[i].q;
        char v[24] = "—";
        if (q.has) fmtPrice(v, sizeof(v), q.val);
        txtOn(v, x + 12, ry + 18, 116, 27, F_M, dim ? C_DIM : C_TEXT);
        changePill(x + w - 12, ry + 18, q, dim, 84);
    }
}

void drawMarkets(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    const MarketRow comm[4] = {
        {"Нефть Brent", RGB(255, 170, 60), &M.brent}, {"Нефть WTI", RGB(255, 120, 60), &M.wti},
        {"Газ", RGB(80, 170, 255), &M.gas}, {"Мазут", RGB(200, 120, 255), &M.heating},
    };
    const MarketRow cryp[4] = {
        {"Bitcoin", RGB(247, 147, 26), &M.btc}, {"Ethereum", RGB(130, 140, 255), &M.eth},
        {"Solana", RGB(20, 241, 149), &M.sol}, {"Toncoin", RGB(0, 152, 234), &M.ton},
    };
    if (full) {
        drawChrome();
        drawScreenHeader("Рынки", "в долларах США");
        txt("Сырьё", 24, 52, F_S, C_ACCENT);
        txt("Криптовалюта", 256, 52, F_S, C_ACCENT);
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool cs = isStale(M.commS, STALE_MARKETS_SEC);
    bool ks = isStale(M.cryptoS, STALE_MARKETS_SEC);
    drawMarketCard(12, 78, comm, full, cs);
    drawMarketCard(244, 78, cryp, full, ks);

    const Section& worst = cs ? M.commS
                         : ks ? M.cryptoS
                         : (ageNow(M.commS) > ageNow(M.cryptoS) ? M.commS : M.cryptoS);
    drawFooter(worst, STALE_MARKETS_SEC);
}

// =====================================================================
//  Экран 5: сводка потерь — главная карточка и четыре плитки
// =====================================================================
void incPill(int xr, int y, long inc, bool has, bool dim, int clearW) {
    char t[24] = "";
    if (has && inc) fmtNum(t, sizeof(t), inc, 0, true);
    pill(xr, y, t, dim ? C_DIM : C_WARN, dim ? C_LINE : lerp565(C_CARD, C_WARN, 48), clearW);
}

// Плашка "день 1 326" в шапке экрана потерь
void drawDayBadge(bool has, long day, bool dim) {
    if (drawnAlready(W - 200, 8, hashMix(hashMix(has, day), dim))) return;
    tft.fillRect(W - 200, 8, 192, 38, C_BG);
    if (!has) return;
    char num[16];
    fmtNum(num, sizeof(num), day, 0);
    useFont(F_M);
    int nw = tft.textWidth(num);
    useFont(F_S);
    int lw = tft.textWidth("день");
    const int h = 34, y = 10, padX = 14, gap = 8;
    int w = padX + lw + gap + nw + padX;
    int x = W - 16 - w;
    uint16_t bg = lerp565(C_BG, dim ? C_DIM : C_ACCENT, 44);
    tft.fillRoundRect(x, y, w, h, h / 2, bg);
    tft.drawRoundRect(x, y, w, h, h / 2, lerp565(C_BG, dim ? C_DIM : C_ACCENT, 110));
    int ny = y + (h - font_m_height) / 2 + 1;
    txt("день", x + padX, ny + (font_m_ascent - font_s_ascent), F_S, C_TEXT2, bg, TL_DATUM, 0, false);
    txt(num, x + padX + lw + gap, ny, F_M, dim ? C_TEXT2 : C_ACCENT, bg, TL_DATUM, 0, false);
}

void drawCurrent(bool full);
// ---------------------------------------------------------------------
//  До удержания значка 3 секунды данные на дисплей не выводятся.
//  После ухода с экрана или открытия меню блокировка восстанавливается.
// ---------------------------------------------------------------------
bool lossUnlocked = false;
constexpr int EYE_X = CX, EYE_Y = 130, EYE_R = 36;
constexpr unsigned long EYE_HOLD_MS = 3000;

void drawEyeBadge() {
    tft.fillSmoothCircle(EYE_X, EYE_Y, EYE_R + 4, C_LINE, C_CARD);
    tft.fillSmoothCircle(EYE_X, EYE_Y, EYE_R, C_BTN, C_LINE);
    drawDetail(DI_HIDDEN, EYE_X, EYE_Y, C_ACCENT, C_BTN);
}

void drawLossesLocked() {
    drawChrome();
    drawScreenHeader("Потери", nullptr);
    panel(12, 52, W - 24, 224);
    drawEyeBadge();
    txt("Данные скрыты", CX, 186, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt("Удерживайте значок 3 секунды", CX, 225, F_S, C_TEXT2, C_CARD, TC_DATUM);
}

unsigned long eyeHoldT0 = 0;

// Кольцо прогресса вокруг глаза
void drawEyeProgress(float p) {
    int end = (int)(360 * p);
    if (end <= 0) return;
    const int r = EYE_R + 4;
    int a0 = 180, a1 = 180 + end;                                           // от 12 часов по часовой
    if (a1 <= 360) tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, a0, a1, C_ACCENT, C_CARD, false);
    else {
        tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, a0, 360, C_ACCENT, C_CARD, false);
        tft.drawSmoothArc(EYE_X, EYE_Y, r, r - 3, 0, a1 - 360, C_ACCENT, C_CARD, false);
    }
}

bool eyeHit(int x, int y) {
    return current == S_LOSSES && !lossUnlocked && abs(x - EYE_X) < EYE_R + 24 && abs(y - EYE_Y) < EYE_R + 24;
}

void eyeHoldStart() {
    eyeHoldT0 = millis();
}

// true — удержали 3 с: экран разблокирован
bool eyeHoldTick() {
    float p = min(1.0f, (millis() - eyeHoldT0) / (float)EYE_HOLD_MS);
    static unsigned long lastRing = 0;
    if (millis() - lastRing > 60) {
        lastRing = millis();
        drawEyeProgress(p);
    }
    if (p < 1) return false;
    lossUnlocked = true;
    drawCurrent(true);
    return true;
}

void eyeHoldCancel() {                     // отпустили раньше — кольцо прогресса убрать
    if (current == S_LOSSES && !lossUnlocked && !menuOpen) drawEyeBadge();
}

void drawLosses(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    struct Tile { const char* name; const Loss* l; DetailIcon icon; };
    const Tile tiles[4] = {{"Танки", &M.tanks, DI_TANK}, {"ББМ", &M.apv, DI_APV},
                           {"Артсистемы", &M.artillery, DI_GUN}, {"БПЛА", &M.uav, DI_UAV}};
    const int hy = 52, hh = 76;
    const int ty[2] = {136, 210}, tx[2] = {12, 244}, tw = 224, th = 66;

    if (!lossUnlocked) {
        if (full) drawLossesLocked();
        return;
    }
    if (full) {
        drawChrome();
        panel(12, hy, W - 24, hh);
        drawScreenHeader("Потери", nullptr);
        drawDetail(DI_PEOPLE, 46, hy + 38, C_ACCENT, C_CARD);
        txt("Личный состав", 82, hy + 6, F_S, C_TEXT2, C_CARD);
        txt("7 дней →", 244, hy + 6, F_S, C_ACCENT, C_CARD);
        txt("За сутки", W - 30, hy + 6, F_S, C_TEXT2, C_CARD, TR_DATUM);
        for (int i = 0; i < 4; i++) {
            int x = tx[i % 2], y = ty[i / 2];
            panel(x, y, tw, th);
            drawDetail(tiles[i].icon, x + 25, y + 33, C_ACCENT, C_CARD);
            txt(tiles[i].name, x + 50, y + 5, F_S, C_TEXT2, C_CARD);
        }
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool stale = isStale(M.lossesS, STALE_LOSSES_SEC);
    drawDayBadge(M.lossesS.has, M.day, stale);
    bool has = M.lossesS.has;
    char v[24] = "—";
    if (has) fmtNum(v, sizeof(v), M.personnel.total, 0);
    txtOn(v, 82, hy + 29, 216, 38, F_T, stale ? C_DIM : C_TEXT);
    incPill(W - 30, hy + 36, M.personnel.inc, has, stale, 144);

    for (int i = 0; i < 4; i++) {
        int x = tx[i % 2], y = ty[i / 2];
        char tv[24] = "—";
        if (has) fmtNum(tv, sizeof(tv), tiles[i].l->total, 0);
        useFont(F_M);
        FontId f = tft.textWidth(tv) <= 90 ? F_M : F_S;
        txtOn(tv, x + 50, y + 28, 90, 33, f, stale ? C_DIM : C_TEXT);
        incPill(x + tw - 9, y + 32, tiles[i].l->inc, has, stale, 74);
    }
    drawFooter(M.lossesS, STALE_LOSSES_SEC);
}

// =====================================================================
//  Цитаты: читалка, открывается значком в углу главного экрана
//  Цитаты лежат на сервере в quotes.txt и приходят по одной: /api/v1/quote
// =====================================================================
struct QuoteState {
    bool open = false;
    int i = 0, count = 0;
    char text[1000] = "";
    char author[80] = "";
    char err[48] = "";
} qs;

constexpr int Q_CARD_X = 16, Q_CARD_Y = 52, Q_CARD_W = W - 32, Q_CARD_H = 202;
constexpr int Q_TEXT_X = Q_CARD_X + 18, Q_TEXT_W = Q_CARD_W - 36 - 18;
constexpr int Q_TEXT_Y0 = Q_CARD_Y + 14, Q_TEXT_Y1 = Q_CARD_Y + Q_CARD_H - 38;
constexpr int Q_BTN_Y = 264, Q_BTN_H = 40;

bool fetchQuote(bool rnd, int idx) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(qs.err, "Нет Wi-Fi", sizeof(qs.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    char path[48];
    if (rnd) snprintf(path, sizeof(path), "/api/v1/quote?random=1");
    else snprintf(path, sizeof(path), "/api/v1/quote?i=%d", idx);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        strlcpy(qs.err, "Неверный адрес", sizeof(qs.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(qs.err, "Сервер недоступен", sizeof(qs.err));
        else snprintf(qs.err, sizeof(qs.err), "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    if (e) {
        strlcpy(qs.err, "Ошибка ответа сервера", sizeof(qs.err));
        return false;
    }
    qs.count = doc["count"] | 0;
    qs.i = doc["i"] | 0;
    strlcpy(qs.text, doc["text"] | "", sizeof(qs.text));
    strlcpy(qs.author, doc["author"] | "", sizeof(qs.author));
    qs.err[0] = '\0';
    return true;
}

// Строки цитаты: абзацы (строки стиха) сохраняются, длинные — переносятся
void buildQuoteLines(FontId f, uint8_t lh) {
    plCount = 0;
    const char* p = qs.text;
    while (*p) {
        const char* nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);
        char para[400];
        snprintf(para, sizeof(para), "%.*s", len, p);
        if (para[0]) plWrap(para, C_TEXT, f, Q_TEXT_W, lh);
        else plAdd("", C_TEXT, lh / 2, f);
        p += len;
        if (*p == '\n') p++;
    }
}

// Текст цитаты: строки и подпись рисуются поверх прежних вместе с фоном — при листании
// цитат карточка не мигает (сама карточка рисуется один раз в drawQuotes)
void drawQuoteBody() {
    sa.x = Q_TEXT_X;
    sa.right = Q_CARD_X + Q_CARD_W - 4;
    sa.y0 = Q_TEXT_Y0;
    sa.y1 = Q_TEXT_Y1;
    sa.bg = C_CARD;
    sa.center = true;

    if (qs.err[0]) {
        plCount = 0;
        plWrap(qs.err, C_WARN, F_M, Q_TEXT_W, 33);
    } else if (!qs.count) {
        plCount = 0;
        plWrap("Цитат пока нет — добавьте их в файл quotes.txt рядом с server.py.", C_TEXT2, F_M, Q_TEXT_W, 33);
    } else {
        buildQuoteLines(F_M, 33);                        // крупно, если влезает
        if (plHeight() > Q_TEXT_Y1 - Q_TEXT_Y0) buildQuoteLines(F_S, 24);   // иначе мельче
    }
    drawScrollArea();

    char a[100] = "";
    if (!qs.err[0] && qs.count && qs.author[0]) snprintf(a, sizeof(a), "— %s", qs.author);
    txt(a, Q_CARD_X + Q_CARD_W - 18, Q_CARD_Y + Q_CARD_H - 30, F_S, C_ACCENT, C_CARD, TR_DATUM, Q_CARD_W - 36);
    char cnt[24] = "";
    if (qs.count && !qs.err[0]) snprintf(cnt, sizeof(cnt), "%d / %d", qs.i + 1, qs.count);
    txt(cnt, W - 16, 18, F_S, C_TEXT2, C_BG, TR_DATUM, 110);
}

void drawQuotes() {
    tft.fillScreen(C_BG);
    drawQuoteIcon(16, 12, C_ACCENT, C_BG);
    txt("Цитаты", 54, 8, F_T, C_TEXT);
    panel(Q_CARD_X, Q_CARD_Y, Q_CARD_W, Q_CARD_H);
    drawQuoteBody();
    calButton(16, Q_BTN_Y, 64, Q_BTN_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(88, Q_BTN_Y, 150, Q_BTN_H, "Случайная", C_BTN, C_TEXT, F_S);
    calButton(246, Q_BTN_Y, 64, Q_BTN_H, "▶", C_BTN, C_TEXT, F_S);
    calButton(318, Q_BTN_Y, W - 16 - 318, Q_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void openQuotes() {
    qs.open = true;
    sa.scroll = 0;
    fetchQuote(true, 0);
    drawCurrent(true);
}

void closeQuotes() {
    qs.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void quotesTouch(int x, int y) {
    if (y >= Q_BTN_Y - 6) {
        if (x >= 318) return closeQuotes();
        if (x < 84 && qs.count) fetchQuote(false, (qs.i - 1 + qs.count) % qs.count);
        else if (x >= 242 && x < 314 && qs.count) fetchQuote(false, (qs.i + 1) % qs.count);
        else if (x >= 84 && x < 242) fetchQuote(true, 0);
        else if (!qs.count) fetchQuote(true, 0);   // сервер был недоступен — пробуем снова
        sa.scroll = 0;
        drawQuoteBody();
        return;
    }
    scrollTouch(y);
}

// =====================================================================
//  Internet checker: окно со списком контрольных точек, открывается шариком
//  в правом верхнем углу главного экрана. Проверяет роутер: /api/v1/net
// =====================================================================
constexpr int NET_MAX = 8;
constexpr unsigned long NET_FORCE_TIMEOUT_MS = 20000;   // ручная проверка идёт несколько секунд

struct NetCheck {
    char name[64];
    bool ok;
    int ms;          // -1 — нет замера
    char err[48];
};

struct NetWin {
    bool open = false;
    bool busy = false;
    bool qr = false;               // вместо списка показан QR-код Wi-Fi
    bool speed = false;            // вместо списка — тест скорости со стрелкой
    bool confirm = false;          // открыт диалог «Перезагрузить сервер?»
    long uptime = -1;              // аптайм роутера в момент запроса, сек
    float load = -1;
    int count = 0;
    NetLevel level = NL_UNKNOWN;
    int okCnt = 0;
    long age = -1;                 // возраст результатов на сервере в момент запроса, сек
    unsigned long fetchedAt = 0;
    char err[120] = "";
    bool info = false;             // err — не ошибка, а сообщение (перезагрузка пошла)
    NetCheck checks[NET_MAX];
} nw;

constexpr int N_CARD_X = 16, N_CARD_Y = 48, N_CARD_W = W - 32, N_CARD_H = 210;   // 8 строк по 24 px
constexpr int N_BTN_Y = 264, N_BTN_H = 40;
// Кнопки внизу: «Проверить» | «QR» | «Скорость» | «Рестарт» | «Закрыть»
constexpr int N_CHECK_W = 110;
constexpr int N_QR_X = 16 + N_CHECK_W + 8, N_QR_W = 40;
constexpr int N_SP_X = N_QR_X + N_QR_W + 8, N_SP_W = 94;
constexpr int N_RB_X = N_SP_X + N_SP_W + 8, N_RB_W = 84;
constexpr int N_CLOSE_X = N_RB_X + N_RB_W + 8;   // до правого края (W - 16)

bool fetchNet(bool force) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(nw.err, "Нет Wi-Fi", sizeof(nw.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(force ? NET_FORCE_TIMEOUT_MS : HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, force ? "/api/v1/net?force=1" : "/api/v1/net")) {
        strlcpy(nw.err, "Неверный адрес", sizeof(nw.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code == 404) strlcpy(nw.err, "Сервер старый: обновите его", sizeof(nw.err));
        else if (code < 0) strlcpy(nw.err, "Сервер недоступен", sizeof(nw.err));
        else snprintf(nw.err, sizeof(nw.err), "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    if (e) {
        strlcpy(nw.err, "Ошибка ответа сервера", sizeof(nw.err));
        return false;
    }
    nw.level = parseNetLevel(doc["state"] | "");
    nw.okCnt = doc["ok"] | 0;
    nw.age = doc["age"].isNull() ? -1L : doc["age"].as<long>();
    nw.fetchedAt = millis();
    nw.uptime = doc["host"]["uptime"].isNull() ? -1L : doc["host"]["uptime"].as<long>();
    nw.load = doc["host"]["load"] | -1.0f;
    nw.info = false;
    nw.count = 0;
    for (JsonVariantConst c : doc["checks"].as<JsonArrayConst>()) {
        if (nw.count >= NET_MAX) break;
        NetCheck& k = nw.checks[nw.count++];
        strlcpy(k.name, c["name"] | "?", sizeof(k.name));
        k.ok = c["ok"] | false;
        k.ms = c["ms"].isNull() ? -1 : c["ms"].as<int>();
        strlcpy(k.err, c["err"] | "", sizeof(k.err));
    }
    // Свой хост: часы сами стучат на SERVER_HOST:SERVER_PORT (как их видит домашняя сеть).
    // Ответ /api/v1/net уже пришёл с сервера; здесь отдельный запрос к /api/v1/status.
    if (nw.count < NET_MAX) {
        NetCheck& k = nw.checks[nw.count++];
        strlcpy(k.name, "Свой хост", sizeof(k.name));
        k.ok = false;
        k.ms = -1;
        k.err[0] = '\0';
        WiFiClient c2;
        HTTPClient h2;
        h2.setTimeout(HTTP_TIMEOUT_MS);
        h2.useHTTP10(true);
        if (h2.begin(c2, SERVER_HOST, SERVER_PORT, "/api/v1/status")) {
            h2.setUserAgent("DIYClock/" FW_FULL);
            unsigned long t0 = millis();
            int code = h2.GET();
            int dt = (int)(millis() - t0);
            if (code == HTTP_CODE_OK) {
                k.ok = true;
                k.ms = dt;
                nw.okCnt++;
            } else if (code < 0) {
                strlcpy(k.err, "недоступен", sizeof(k.err));
            } else {
                snprintf(k.err, sizeof(k.err), "HTTP %d", code);
            }
            h2.end();
        } else {
            strlcpy(k.err, "Неверный адрес", sizeof(k.err));
        }
        if (!k.ok && nw.level == NL_OK) nw.level = NL_PARTIAL;
    }
    // итог на главном экране — сразу свежий, не дожидаясь следующего опроса
    netSum.level = nw.level;
    netSum.ok = nw.okCnt;
    netSum.total = nw.count;
    nw.err[0] = '\0';
    return true;
}

// «3 дн 4 ч», «5 ч 12 мин», «12 мин»
void fmtUptime(long s, char* out, size_t n) {
    long d = s / 86400, h = s % 86400 / 3600, m = s % 3600 / 60;
    if (d) snprintf(out, n, "%ld дн %ld ч", d, h);
    else if (h) snprintf(out, n, "%ld ч %ld мин", h, m);
    else snprintf(out, n, "%ld мин", m);
}

void drawNetHeader() {
    char a[80], up[80];
    a[0] = up[0] = '\0';
    if (!nw.err[0] && nw.age >= 0) {
        char ag[32];
        fmtAge(nw.age + (long)((millis() - nw.fetchedAt) / 1000), ag, sizeof(ag));
        snprintf(a, sizeof(a), "%d из %d · %s", nw.okCnt, nw.count, ag);
    }
    if (!nw.err[0] && nw.uptime >= 0) {
        char u[32];
        fmtUptime(nw.uptime + (long)((millis() - nw.fetchedAt) / 1000), u, sizeof(u));
        snprintf(up, sizeof(up), "сервер: %s", u);
    }
    drawGlobe(30, 26, 13, netColor(nw.err[0] ? NL_UNKNOWN : nw.level), C_BG);
    txt(a, W - 16, 4, F_S, netColor(nw.level), C_BG, TR_DATUM, 300);
    txt(up, W - 16, 25, F_S, C_TEXT2, C_BG, TR_DATUM, 300);
}

void drawNetBody() {
    // Карточка стирается, только если меняется её раскладка (число строк, ошибка/список);
    // иначе после «Проверить» строки обновляются поверх старых — без мигания
    const bool list = !(nw.err[0] || nw.count == 0);
    if (!drawnAlready(N_CARD_X, N_CARD_Y, hashMix(list, list ? nw.count : 0)) || !list)
        panel(N_CARD_X, N_CARD_Y, N_CARD_W, N_CARD_H);
    if (!list) {
        const char* msg = nw.err[0] ? nw.err : "Проверок ещё не было — нажмите «Проверить».";
        sa.x = N_CARD_X + 18;
        sa.right = N_CARD_X + N_CARD_W - 4;
        sa.y0 = N_CARD_Y + 14;
        sa.y1 = N_CARD_Y + N_CARD_H - 14;
        sa.bg = C_CARD;
        sa.center = true;
        sa.scroll = 0;
        plCount = 0;
        plWrap(msg, nw.info ? C_TEXT : (nw.err[0] ? C_WARN : C_TEXT2), F_M, N_CARD_W - 54, 33);
        drawScrollArea();
        return;
    }
    const int top = N_CARD_Y + 6, avail = N_CARD_H - 12;
    const int rowH = min(36, avail / nw.count);
    int y = top + (avail - rowH * nw.count) / 2;
    useFont(F_S);
    const int th = tft.fontHeight();
    for (int i = 0; i < nw.count; i++, y += rowH) {
        const NetCheck& k = nw.checks[i];
        int cy = y + rowH / 2;
        if (i && rowH >= 28) tft.drawFastHLine(N_CARD_X + 14, y, N_CARD_W - 28, C_LINE);
        tft.fillSmoothCircle(N_CARD_X + 22, cy, 6, k.ok ? C_GOOD : C_BAD, C_CARD);
        char right[48];
        if (k.ok && k.ms >= 0) snprintf(right, sizeof(right), "%d мс", k.ms);
        else if (k.ok) strlcpy(right, "есть", sizeof(right));
        else strlcpy(right, k.err[0] ? k.err : "нет ответа", sizeof(right));
        const int rightX = N_CARD_X + N_CARD_W - 16;
        useFont(F_S);
        int rw = tft.textWidth(right);
        int maxW = N_CARD_W - 16 - rw - 16 - 40;
        // правое значение с запасом слева, чтобы стереть прежнее, более длинное
        txt(right, rightX, cy - th / 2, F_S, k.ok ? C_TEXT2 : C_BAD, C_CARD, TR_DATUM,
            rightX - (N_CARD_X + 40) - maxW);
        // название обрезаем, чтобы не наехало на значение справа
        char nm[64];
        strlcpy(nm, k.name, sizeof(nm));
        while (nm[0] && tft.textWidth(nm) > maxW) {
            int l = strlen(nm) - 1;
            while (l > 0 && (nm[l] & 0xC0) == 0x80) l--;   // не резать UTF-8 посередине символа
            nm[l] = '\0';
        }
        txt(nm, N_CARD_X + 40, cy - th / 2, F_S, C_TEXT, C_CARD, TL_DATUM, maxW);
    }
}

void drawNetButtons() {
    calButton(16, N_BTN_Y, N_CHECK_W, N_BTN_H, nw.busy ? "Проверка" : "Проверить",
              C_BTN, nw.busy ? C_TEXT2 : C_TEXT, F_S);
    calButton(N_QR_X, N_BTN_Y, N_QR_W, N_BTN_H, "QR", C_BTN, C_TEXT, F_S);
    calButton(N_SP_X, N_BTN_Y, N_SP_W, N_BTN_H, "Скорость", C_BTN, C_TEXT, F_S);
    calButton(N_RB_X, N_BTN_Y, N_RB_W, N_BTN_H, "Рестарт", C_BTN, C_BAD, F_S);
    calButton(N_CLOSE_X, N_BTN_Y, W - 16 - N_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

// ---------- QR-код Wi-Fi: телефон подключается, наведя камеру ----------
// Формат WIFI:T:WPA;S:<сеть>;P:<пароль>;; — спецсимволы \ ; , : " экранируются обратной чертой
size_t qrEscape(char* out, size_t n, const char* s) {
    size_t k = 0;
    for (; *s && k + 2 < n; s++) {
        if (strchr("\\;,:\"", *s)) out[k++] = '\\';
        out[k++] = *s;
    }
    out[k] = '\0';
    return k;
}

void buildWifiQrText(char* out, size_t n) {
    char ss[80], pw[140];
    qrEscape(ss, sizeof(ss), QR_WIFI_SSID);
    qrEscape(pw, sizeof(pw), QR_WIFI_PASS);
    if (pw[0]) snprintf(out, n, "WIFI:T:WPA;S:%s;P:%s;;", ss, pw);
    else snprintf(out, n, "WIFI:T:nopass;S:%s;;", ss);
}

// Наименьшая версия QR, в которую текст влезает в байтовом режиме с коррекцией M.
// Библиотека сама не проверяет переполнение — поэтому считаем по таблице ёмкости.
uint8_t qrVersionFor(size_t len) {
    static const uint8_t capM[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};
    for (uint8_t v = 1; v <= sizeof(capM); v++)
        if (len <= capM[v - 1]) return v;
    return 0;
}

// Перенос по символам (пароль без пробелов не разбить по словам); UTF-8 не режется
int wrapChars(const char* s, int maxW, char out[][128], int maxLines, FontId f) {
    useFont(f);
    int n = 0;
    while (*s && n < maxLines) {
        int len = 0, fit = 0;
        char buf[128];
        while (s[len] && len < 120) {
            int cl = 1;
            while ((s[len + cl] & 0xC0) == 0x80) cl++;
            memcpy(buf, s, len + cl);
            buf[len + cl] = '\0';
            if (fit && tft.textWidth(buf) > maxW) break;
            len += cl;
            fit = len;
        }
        snprintf(out[n++], 128, "%.*s", fit, s);
        s += fit;
    }
    if (*s && n > 0 && strlen(out[n - 1]) + 4 < 128) strcat(out[n - 1], "…");
    return n;
}

constexpr int QR_BOX = 228;                      // белый квадрат с кодом, px
constexpr int QR_X = 16, QR_Y = 30;

void drawWifiQr() {
    tft.fillScreen(C_BG);
    char text[240];
    buildWifiQrText(text, sizeof(text));
    uint8_t ver = qrVersionFor(strlen(text));

    const int tx = QR_X + QR_BOX + 20;           // текст справа от кода
    txt("Wi-Fi", tx, 30, F_T, C_TEXT);
    if (!ver) {
        txt("Слишком длинное имя", tx, 76, F_S, C_WARN);
        txt("или пароль сети", tx, 100, F_S, C_WARN);
    } else {
        QRCode qr;
        static uint8_t buf[420];                 // хватает до версии 10 (qrcode_getBufferSize(10) = 407)
        qrcode_initText(&qr, buf, ver, ECC_MEDIUM, text);
        const int quiet = 2;                     // белая рамка, модулей
        int scale = QR_BOX / (qr.size + 2 * quiet);
        int side = scale * (qr.size + 2 * quiet);
        int ox = QR_X + (QR_BOX - side) / 2, oy = QR_Y + (QR_BOX - side) / 2;
        tft.fillRoundRect(QR_X, QR_Y, QR_BOX, QR_BOX, 10, 0xFFFF);   // всегда чёрным по белому
        for (int y = 0; y < qr.size; y++)
            for (int x = 0; x < qr.size; x++)
                if (qrcode_getModule(&qr, x, y))
                    tft.fillRect(ox + (x + quiet) * scale, oy + (y + quiet) * scale, scale, scale, 0x0000);
    }

    // имя сети и пароль — переносим, если длинные
    const int tw = W - 16 - tx;
    char lines[4][128];
    int y = 76;
    txt("Сеть", tx, y, F_S, C_TEXT2);
    y += 24;
    int n = wrapChars(QR_WIFI_SSID, tw, lines, 2, F_M);
    for (int i = 0; i < n; i++, y += 30) txt(lines[i], tx, y, F_M, C_TEXT);
#if QR_SHOW_PASS
    if (QR_WIFI_PASS[0]) {
        y += 8;
        txt("Пароль", tx, y, F_S, C_TEXT2);
        y += 24;
        n = wrapChars(QR_WIFI_PASS, tw, lines, min(3, (N_BTN_Y - 10 - y) / 30), F_M);
        for (int i = 0; i < n; i++, y += 30) txt(lines[i], tx, y, F_M, C_TEXT);
    }
#endif
    if (y <= 206) {                               // подсказка, если осталось место
        txt("Наведите камеру", tx, 214, F_S, C_TEXT2);
        txt("телефона на код", tx, 236, F_S, C_TEXT2);
    }

    calButton(16, N_BTN_Y, N_CLOSE_X - 8 - 16, N_BTN_H, "← К сети", C_BTN, C_TEXT, F_S);
    calButton(N_CLOSE_X, N_BTN_Y, W - 16 - N_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

// ---------- Скорость: две вкладки ----------
//  «Быстрый»  — роутер качает файл (Selectel), большой стрелочный прибор 0–100 Мбит/с.
//  «Speedtest» — Speedtest by Ookla на роутере: прибор поменьше и таблица — пинг, джиттер,
//                загрузка, отдача, потери, сервер, провайдер.

// Геометрия прибора — своя на каждой вкладке
struct GaugeGeo { int cx, cy, r, ir, nl, lab; };
constexpr GaugeGeo GEO_FAST = {CX, 168, 112, 100, 84, 128};
constexpr GaugeGeo GEO_OOKLA = {124, 166, 92, 82, 66, 106};
constexpr int G_A0 = 60, G_SWEEP = 240;           // углы TFT_eSPI: 0° — низ, по часовой; дуга 60°…300°
constexpr float G_MAX = 100.0f;                   // Мбит/с на конце шкалы
constexpr unsigned long SPEED_POLL_MS = 1000;      // реже — меньше рывков стрелки и нагрузки на роутер
constexpr unsigned long SPEED_HTTP_MS = 2500;      // короткий таймаут: часы не «висят», сбой опроса не страшен
constexpr int SPEED_MAX_FAILS = 5;                 // столько неудачных опросов подряд — тест считаем прерванным
constexpr int S_BACK_W = 120, S_AGAIN_X = 16 + S_BACK_W + 8, S_CLOSE_X = 318;
constexpr int S_TAB_Y = 6, S_TAB_H = 34, S_TAB1_X = 16, S_TAB1_W = 104, S_TAB2_X = 126, S_TAB2_W = 118;
constexpr int O_PX = 238, O_PW = W - 16 - O_PX;   // таблица Speedtest справа от прибора
constexpr int O_ROW_Y = 54, O_ROW_H = 29;

GaugeGeo geo = GEO_FAST;

// Анимация стрелки (общая для обеих вкладок, сбрасывается при перерисовке)
struct GaugeAnim {
    float shown = 0;              // где стрелка сейчас (плавно догоняет цель)
    float drawnNeedle = -1;       // значение, с которым стрелка нарисована
    int arcEnd = G_A0;            // докуда закрашена дуга
    uint16_t arcColor = 0;
    char drawnText[16] = "";
} ga;

// «Быстрый» тест: /api/v1/speed
struct SpeedState {
    bool running = false, done = false;
    float cur = 0, avg = 0, mb = 0, sec = 0;
    char err[80] = "";
    unsigned long lastPoll = 0;
} sp;

// Speedtest by Ookla: /api/v1/ookla
struct OoklaState {
    bool running = false, done = false;
    char phase[12] = "";          // start / ping / download / upload / done
    float ping = -1, jitter = -1, dl = -1, ul = -1, loss = -1;
    char server[64] = "";
    char isp[48] = "";
    char err[80] = "";
    unsigned long lastPoll = 0;
} ookla;

uint8_t speedTab = 0;             // 0 — «Быстрый», 1 — «Speedtest»

// Общий HTTP-запрос к серверу за состоянием теста; start — POST (запустить)
bool speedHttp(const char* path, bool start, char* err, size_t errN, JsonDocument& doc) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(err, "Нет Wi-Fi", errN);
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(SPEED_HTTP_MS);
    client.setTimeout(SPEED_HTTP_MS);
    http.useHTTP10(true);
    http.setReuse(false);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        strlcpy(err, "Неверный адрес", errN);
        return false;
    }
    service();
    http.setUserAgent("DIYClock/" FW_FULL);
    int code;
    if (start) {
        http.addHeader("Content-Type", "application/json");
        code = http.POST((uint8_t*)"{}", 2);
    } else {
        code = http.GET();
    }
    if (code != HTTP_CODE_OK) {
        if (code == 404 || code == 405) strlcpy(err, "Сервер старый: обновите его", errN);
        else if (code < 0) strlcpy(err, "Сервер недоступен", errN);
        else snprintf(err, errN, "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    return !e;
}

// Опрос во время теста: одиночный сбой (роутер занят — канал забит тестом) не обрывает
// тест на часах, сдаёмся только после SPEED_MAX_FAILS неудач подряд
bool speedRequest(bool start) {
    static int fails = 0;
    JsonDocument doc;
    char err[80];
    if (!speedHttp("/api/v1/speed", start, err, sizeof(err), doc)) {
        if (!start && ++fails < SPEED_MAX_FAILS) return false;
        fails = 0;
        strlcpy(sp.err, err, sizeof(sp.err));
        sp.running = false;
        sp.done = true;
        return false;
    }
    fails = 0;
    sp.running = doc["running"] | false;
    sp.done = doc["done"] | false;
    sp.cur = doc["cur"] | 0.0f;
    sp.avg = doc["avg"] | 0.0f;
    sp.mb = doc["mb"] | 0.0f;
    sp.sec = doc["sec"] | 0.0f;
    strlcpy(sp.err, doc["err"] | "", sizeof(sp.err));
    return true;
}

bool ooklaRequest(bool start) {
    static int fails = 0;
    JsonDocument doc;
    char err[80];
    if (!speedHttp("/api/v1/ookla", start, err, sizeof(err), doc)) {
        if (!start && ++fails < SPEED_MAX_FAILS) return false;
        fails = 0;
        strlcpy(ookla.err, err, sizeof(ookla.err));
        ookla.running = false;
        ookla.done = true;
        return false;
    }
    fails = 0;
    ookla.running = doc["running"] | false;
    ookla.done = doc["done"] | false;
    strlcpy(ookla.phase, doc["phase"] | "", sizeof(ookla.phase));
    ookla.ping = doc["ping"].isNull() ? -1.0f : doc["ping"].as<float>();
    ookla.jitter = doc["jitter"].isNull() ? -1.0f : doc["jitter"].as<float>();
    ookla.dl = doc["dl"].isNull() ? -1.0f : doc["dl"].as<float>();
    ookla.ul = doc["ul"].isNull() ? -1.0f : doc["ul"].as<float>();
    ookla.loss = doc["loss"].isNull() ? -1.0f : doc["loss"].as<float>();
    strlcpy(ookla.server, doc["server"] | "", sizeof(ookla.server));
    strlcpy(ookla.isp, doc["isp"] | "", sizeof(ookla.isp));
    strlcpy(ookla.err, doc["err"] | "", sizeof(ookla.err));
    return true;
}

// Точка на окружности шкалы: v в Мбит/с, r — радиус
void gaugePoint(float v, int r, int& x, int& y) {
    float a = (G_A0 + G_SWEEP * constrain(v, 0.0f, G_MAX) / G_MAX) * DEG_TO_RAD;
    x = geo.cx - (int)lroundf(r * sinf(a));
    y = geo.cy + (int)lroundf(r * cosf(a));
}

void drawNeedle(float v, uint16_t c) {
    float a = (G_A0 + G_SWEEP * constrain(v, 0.0f, G_MAX) / G_MAX) * DEG_TO_RAD;
    float s = sinf(a), co = cosf(a);
    int tx = geo.cx - (int)lroundf(geo.nl * s), ty = geo.cy + (int)lroundf(geo.nl * co);
    int bx = (int)lroundf(6 * co), by = (int)lroundf(6 * s);                    // поперёк стрелки у оси
    int rx = geo.cx + (int)lroundf(14 * s), ry = geo.cy - (int)lroundf(14 * co);  // хвостик за осью
    tft.fillTriangle(tx, ty, geo.cx + bx, geo.cy + by, geo.cx - bx, geo.cy - by, c);
    tft.fillTriangle(rx, ry, geo.cx + bx, geo.cy + by, geo.cx - bx, geo.cy - by, c);
}

uint16_t speedColor(float v) {              // чем быстрее, тем «зеленее»
    if (v < 10) return C_BAD;
    if (v < 40) return C_WARN;
    return C_GOOD;
}

int gaugeTextY() { return geo.cy + geo.r * 27 / 100; }
int gaugeUnitY() { return geo.cy + geo.r * 62 / 100; }

void drawGaugeUnit(const char* unit) {
    txt(unit, geo.cx, gaugeUnitY(), F_S, C_TEXT2, C_BG, TC_DATUM, geo.r * 2 - 20);
}

void drawGaugeFace(const char* unit) {
    tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, G_A0, G_A0 + G_SWEEP, C_LINE, C_BG, true);
    for (int i = 0; i <= 20; i++) {                 // риски: каждые 5 Мбит/с, крупные — каждые 10
        float v = G_MAX * i / 20;
        int x0, y0, x1, y1;
        gaugePoint(v, geo.ir - ((i % 2) ? 8 : 12), x0, y0);
        gaugePoint(v, geo.ir - 3, x1, y1);
        tft.drawWideLine(x0, y0, x1, y1, (i % 2) ? 1.5f : 2.5f, (i % 2) ? C_DIM : C_TEXT2, C_BG);
    }
    for (int v = 0; v <= 100; v += 20) {            // подписи снаружи дуги
        int x, y;
        gaugePoint(v, geo.lab, x, y);
        char b[8];
        snprintf(b, sizeof(b), "%d", v);
        useFont(F_S);
        txt(b, x, y - tft.fontHeight() / 2, F_S, C_TEXT2, C_BG, TC_DATUM);
    }
    drawGaugeUnit(unit);
    ga.arcEnd = G_A0;
    ga.arcColor = 0;
    ga.drawnNeedle = -1;
    ga.drawnText[0] = '\0';
}

// Кадр анимации: стрелка плавно догоняет target, дуга закрашивается за ней
void gaugeAnimate(float target) {
    ga.shown += (target - ga.shown) * 0.12f;          // пружинка без перелёта
    if (fabsf(target - ga.shown) < 0.05f) ga.shown = target;
    if (fabsf(ga.shown - ga.drawnNeedle) < 0.05f) return;

    int end = G_A0 + (int)lroundf(G_SWEEP * constrain(ga.shown, 0.0f, G_MAX) / G_MAX);
    uint16_t col = speedColor(ga.shown);
    if (end < ga.arcEnd) tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, end, ga.arcEnd, C_LINE, C_BG, false);
    if (col != ga.arcColor && end > G_A0) {           // цвет сменился — перекрасить всю закрашенную часть
        tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, G_A0, end, col, C_BG, false);
    } else if (end > ga.arcEnd) {
        tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, ga.arcEnd, end, col, C_BG, false);
    }
    ga.arcEnd = end;
    ga.arcColor = col;

    if (ga.drawnNeedle >= 0) drawNeedle(ga.drawnNeedle, C_BG);   // стереть старую стрелку

    char t[16];
    fmtNum(t, sizeof(t), ga.shown, ga.shown < 100 ? 1 : 0);
    if (strcmp(t, ga.drawnText)) {
        strlcpy(ga.drawnText, t, sizeof(ga.drawnText));
        txt(t, geo.cx, gaugeTextY(), F_T, C_TEXT, C_BG, TC_DATUM, geo.r + 8);
    }
    drawNeedle(ga.shown, C_OBS);
    tft.fillSmoothCircle(geo.cx, geo.cy, 10, C_TEXT2, C_BG);
    tft.fillSmoothCircle(geo.cx, geo.cy, 4, C_BG, C_TEXT2);
    ga.drawnNeedle = ga.shown;
}

// ---------- шапка: вкладки и строка состояния ----------
void drawSpeedTabs() {
    calButton(S_TAB1_X, S_TAB_Y, S_TAB1_W, S_TAB_H, "Быстрый",
              speedTab == 0 ? C_ACCENT : C_BTN, speedTab == 0 ? C_BG : C_TEXT, F_S);
    calButton(S_TAB2_X, S_TAB_Y, S_TAB2_W, S_TAB_H, "Speedtest",
              speedTab == 1 ? C_ACCENT : C_BTN, speedTab == 1 ? C_BG : C_TEXT, F_S);
}

const char* ooklaPhaseText() {
    if (!strcmp(ookla.phase, "ping")) return "Пинг…";
    if (!strcmp(ookla.phase, "download")) return "Загрузка…";
    if (!strcmp(ookla.phase, "upload")) return "Отдача…";
    if (!strcmp(ookla.phase, "done")) return "Готово";
    return "Подключаюсь…";
}

void drawSpeedStatus() {
    char b[96] = "";
    const char* err = speedTab ? ookla.err : sp.err;
    if (err[0]) {
        snprintf(b, sizeof(b), "%s", err);
    } else if (!(speedTab ? (ookla.running || ookla.done) : (sp.running || sp.done))) {
        snprintf(b, sizeof(b), "Нажмите «Старт»");
    } else if (speedTab == 0) {
        if (sp.running) snprintf(b, sizeof(b), "Качаю… %.0f МБ", sp.mb);
        else if (sp.done) {
            char a[16], t[16];
            fmtNum(a, sizeof(a), sp.mb, 0);
            fmtNum(t, sizeof(t), sp.sec, 1);
            snprintf(b, sizeof(b), "%s МБ за %s с", a, t);
        }
    } else if (ookla.running || ookla.done) {
        snprintf(b, sizeof(b), "%s", ooklaPhaseText());
    }
    txt(b, W - 16, 14, F_S, err[0] ? C_WARN : C_TEXT2, C_BG, TR_DATUM, W - 16 - (S_TAB2_X + S_TAB2_W) - 8);
}

void drawSpeedButtons() {
    bool run = speedTab ? ookla.running : sp.running;
    bool was = speedTab ? ookla.done : sp.done;
    calButton(16, N_BTN_Y, S_BACK_W, N_BTN_H, "← К сети", C_BTN, C_TEXT, F_S);
    if (run) calButton(S_AGAIN_X, N_BTN_Y, S_CLOSE_X - 8 - S_AGAIN_X, N_BTN_H, "Идёт тест…", C_BTN, C_TEXT2, F_S);
    else calButton(S_AGAIN_X, N_BTN_Y, S_CLOSE_X - 8 - S_AGAIN_X, N_BTN_H, was ? "Ещё раз" : "▶ Старт",
                   was ? C_BTN : C_GOOD, was ? C_TEXT : C_BG, F_S);
    calButton(S_CLOSE_X, N_BTN_Y, W - 16 - S_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

// ---------- таблица Speedtest ----------
void ooklaRow(int i, const char* label, const char* val, bool active) {
    int y = O_ROW_Y + i * O_ROW_H;
    useFont(F_S);
    int lw = tft.textWidth(label);
    txt(label, O_PX, y, F_S, active ? C_ACCENT : C_TEXT2, C_BG);
    // значение справа; длинное (сервер, провайдер) обрезаем, чтобы не наехало на подпись
    char v[64];
    strlcpy(v, val, sizeof(v));
    int maxW = O_PW - lw - 10;
    while (v[0] && tft.textWidth(v) > maxW) {
        int l = strlen(v) - 1;
        while (l > 0 && (v[l] & 0xC0) == 0x80) l--;
        v[l] = '\0';
    }
    txt(v, O_PX + O_PW, y, F_S, active ? C_ACCENT : C_TEXT, C_BG, TR_DATUM, maxW);
}

void fmtOpt(char* out, size_t n, float v, int dec, const char* unit) {
    if (v < 0) {
        strlcpy(out, "—", n);
        return;
    }
    char t[16];
    fmtNum(t, sizeof(t), v, dec);
    snprintf(out, n, "%s %s", t, unit);
}

void drawOoklaTable() {
    char b[32];
    bool ph = !strcmp(ookla.phase, "ping"), pd = !strcmp(ookla.phase, "download"), pu = !strcmp(ookla.phase, "upload");
    fmtOpt(b, sizeof(b), ookla.ping, 1, "мс");     ooklaRow(0, "Пинг", b, ph);
    fmtOpt(b, sizeof(b), ookla.jitter, 1, "мс");   ooklaRow(1, "Джиттер", b, ph);
    fmtOpt(b, sizeof(b), ookla.dl, 1, "Мбит/с");   ooklaRow(2, "Загрузка", b, pd);
    fmtOpt(b, sizeof(b), ookla.ul, 1, "Мбит/с");   ooklaRow(3, "Отдача", b, pu);
    fmtOpt(b, sizeof(b), ookla.loss, 1, "%");      ooklaRow(4, "Потери", b, false);
    ooklaRow(5, "Сервер", ookla.server[0] ? ookla.server : "—", false);
    ooklaRow(6, "Провайдер", ookla.isp[0] ? ookla.isp : "—", false);
}

// Что показывает стрелка на вкладке Speedtest и подпись под числом
float ooklaGaugeValue() {
    if (!strcmp(ookla.phase, "upload")) return max(0.0f, ookla.ul);
    if (!strcmp(ookla.phase, "download") || !strcmp(ookla.phase, "done")) return max(0.0f, ookla.dl);
    return 0;
}
const char* ooklaUnit() {
    if (!strcmp(ookla.phase, "upload")) return "отдача, Мбит/с";
    if (!strcmp(ookla.phase, "download") || !strcmp(ookla.phase, "done")) return "загрузка, Мбит/с";
    return "Мбит/с";
}

void drawSpeedScreen() {
    tft.fillScreen(C_BG);
    geo = speedTab ? GEO_OOKLA : GEO_FAST;
    drawSpeedTabs();
    drawGaugeFace(speedTab ? ooklaUnit() : "Мбит/с");
    if (speedTab) drawOoklaTable();
    drawSpeedStatus();
    drawSpeedButtons();
}

void speedFrame() {
    if (speedTab == 0) {
        bool was = sp.running;
        if (sp.running && millis() - sp.lastPoll >= SPEED_POLL_MS) {
            sp.lastPoll = millis();
            speedRequest(false);
            drawSpeedStatus();
            if (was != sp.running) drawSpeedButtons();
        }
        gaugeAnimate(sp.running ? sp.cur : sp.avg);
    } else {
        bool was = ookla.running;
        if (ookla.running && millis() - ookla.lastPoll >= SPEED_POLL_MS) {
            char before[12];
            strlcpy(before, ookla.phase, sizeof(before));
            ookla.lastPoll = millis();
            ooklaRequest(false);
            drawSpeedStatus();
            drawOoklaTable();
            if (strcmp(before, ookla.phase)) {           // новая фаза: подпись и стрелка с нуля для отдачи
                drawGaugeUnit(ooklaUnit());
                if (!strcmp(ookla.phase, "upload")) ga.shown = 0;
            }
            if (was != ookla.running) drawSpeedButtons();
        }
        gaugeAnimate(ooklaGaugeValue());
    }
}

void speedStart() {
    // Сразу показать, что кнопка сработала, — запрос к серверу идёт следом
    txt("Запуск…", W - 16, 14, F_S, C_TEXT2, C_BG, TR_DATUM, W - 16 - (S_TAB2_X + S_TAB2_W) - 8);
    if (speedTab == 0) {
        sp.err[0] = '\0';
        sp.cur = sp.avg = sp.mb = sp.sec = 0;
        sp.running = true;
        sp.done = false;
        speedRequest(true);
        sp.lastPoll = millis();
    } else {
        ookla = OoklaState();
        ookla.running = true;
        ooklaRequest(true);
        ookla.lastPoll = millis();
        drawOoklaTable();
        drawGaugeUnit(ooklaUnit());
    }
    drawSpeedStatus();
    drawSpeedButtons();
}

// Переключение вкладки — только показать её; тест запускается кнопкой «Старт»
void speedTabSelect(uint8_t tab) {
    speedTab = tab;
    ga.shown = 0;
    drawCurrent(true);
}

// ---------- перезагрузка сервера: только через диалог подтверждения ----------
constexpr int D_X = 50, D_Y = 64, D_W = W - 100, D_H = 180;
constexpr int D_BTN_Y = D_Y + D_H - 58, D_BTN_H = 42;
constexpr int D_CANCEL_X = D_X + 18, D_OK_X = D_X + D_W / 2 + 6, D_BTN_W = D_W / 2 - 24;

// Диалог подтверждения: заголовок, две строки пояснения, «Отмена» / «Перезагрузить»
void drawConfirmDialog(const char* title, const char* l1, const char* l2) {
    tft.fillRoundRect(D_X - 3, D_Y - 3, D_W + 6, D_H + 6, 16, C_BG);      // тень-рамка
    panel(D_X, D_Y, D_W, D_H);
    tft.fillRoundRect(CX - 22, D_Y + 7, 44, 4, 2, C_BAD);
    txt(title, D_X + D_W / 2, D_Y + 18, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(l1, D_X + D_W / 2, D_Y + 58, F_S, C_TEXT2, C_CARD, TC_DATUM);
    txt(l2, D_X + D_W / 2, D_Y + 80, F_S, C_TEXT2, C_CARD, TC_DATUM);
    calButton(D_CANCEL_X, D_BTN_Y, D_BTN_W, D_BTN_H, "Отмена", C_BTN, C_TEXT, F_S);
    calButton(D_OK_X, D_BTN_Y, D_BTN_W, D_BTN_H, "Перезагрузить", C_BAD, C_BG, F_S);
}

bool dialogOkHit(int x, int y) {
    return y >= D_BTN_Y - 6 && y < D_BTN_Y + D_BTN_H + 6 && x >= D_OK_X - 4 && x < D_OK_X + D_BTN_W + 4;
}

void drawRebootDialog() {
    drawConfirmDialog("Перезагрузить сервер?", "Интернет и часы пропадут", "примерно на 1–2 минуты.");
}

bool postReboot() {
    if (!REBOOT_TOKEN[0]) {
        strlcpy(nw.err, "Перезагрузка не настроена: задайте REBOOT_TOKEN в secrets.h и server.conf", sizeof(nw.err));
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(nw.err, "Нет Wi-Fi", sizeof(nw.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/reboot")) {
        strlcpy(nw.err, "Неверный адрес", sizeof(nw.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    http.addHeader("X-Token", REBOOT_TOKEN);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST("{}");
    http.end();
    if (code == HTTP_CODE_OK) {
        strlcpy(nw.err, "Сервер перезагружается. Связь вернётся через 1–2 минуты.", sizeof(nw.err));
        nw.info = true;
        return true;
    }
    if (code == 403) strlcpy(nw.err, "Сервер отказал: проверьте REBOOT_TOKEN", sizeof(nw.err));
    else if (code == 404) strlcpy(nw.err, "Сервер старый: обновите его", sizeof(nw.err));
    else if (code < 0) strlcpy(nw.err, "Сервер недоступен", sizeof(nw.err));
    else snprintf(nw.err, sizeof(nw.err), "Ошибка сервера: HTTP %d", code);
    return false;
}

void drawNet(bool full) {
    static unsigned long lastHdr = 0;
    if (nw.qr) {
        if (full) drawWifiQr();
        return;
    }
    if (nw.speed) {
        if (full) drawSpeedScreen();
        speedFrame();
        return;
    }
    if (full) {
        tft.fillScreen(C_BG);
        txt("Сеть", 54, 10, F_M, C_TEXT);
        drawNetHeader();
        drawNetBody();
        drawNetButtons();
        if (nw.confirm) drawRebootDialog();
        lastHdr = millis();
    } else if (!nw.confirm && millis() - lastHdr > AGE_REDRAW_MS) {   // «N мин назад» идёт само
        lastHdr = millis();
        drawNetHeader();
    }
}

void netRecheck() {
    nw.busy = true;
    drawNetButtons();
    fetchNet(true);
    nw.busy = false;
    drawNetHeader();
    drawNetBody();
    drawNetButtons();
}

void openNet() {
    nw.open = true;
    nw.qr = false;
    nw.speed = false;
    nw.confirm = false;
    fetchNet(false);
    drawCurrent(true);
}

void closeNet() {
    nw.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void netTouch(int x, int y) {
    if (nw.speed) {                                // скорость: вкладки сверху; Назад / Ещё раз / Закрыть
        if (y < S_TAB_Y + S_TAB_H + 6) {
            if (x < S_TAB2_X - 3 && speedTab != 0) speedTabSelect(0);
            else if (x >= S_TAB2_X - 3 && x < S_TAB2_X + S_TAB2_W + 6 && speedTab != 1) speedTabSelect(1);
            return;
        }
        if (y < N_BTN_Y - 6) return;
        if (x >= S_CLOSE_X) return closeNet();
        if (x >= S_AGAIN_X - 4) {
            bool run = speedTab ? ookla.running : sp.running;
            if (!run) {
                ga.shown = 0;
                speedStart();
            }
            return;
        }
        nw.speed = false;
        drawCurrent(true);
        return;
    }
    if (nw.qr) {                                   // в окне QR: «Закрыть» или назад к списку
        if (y >= N_BTN_Y - 6 && x >= N_CLOSE_X) return closeNet();
        nw.qr = false;
        drawCurrent(true);
        return;
    }
    if (nw.confirm) {                              // диалог: «Перезагрузить» или что угодно — отмена
        nw.confirm = false;
        if (dialogOkHit(x, y)) {
            postReboot();
            nw.count = 0;                          // список устарел — вместо него сообщение
        }
        drawCurrent(true);
        return;
    }
    if (y < N_BTN_Y - 6) return;
    if (x >= N_CLOSE_X) return closeNet();
    if (x >= N_RB_X - 4) {
        nw.confirm = true;
        drawRebootDialog();
        return;
    }
    if (x >= N_SP_X - 4) {
        nw.speed = true;                           // открыли «Скорость» — тест запускается кнопкой «Старт»
        ga.shown = 0;
        drawCurrent(true);
        return;
    }
    if (x >= N_QR_X - 4) {
        nw.qr = true;
        drawCurrent(true);
        return;
    }
    netRecheck();
}

// =====================================================================
//  Настройки: тема оформления, состояние микроконтроллера, его перезагрузка.
//  Открываются шестерёнкой в правом нижнем углу главного экрана.
// =====================================================================
struct SetWin {
    bool open = false;
    bool confirm = false;             // диалог «Перезагрузить часы?»
    unsigned long lastInfo = 0;
} st;

constexpr int ST_SW_Y = 70, ST_SW_W = 52, ST_SW_H = 42, ST_SW_GAP = 4;    // образцы тем
constexpr int ST_INFO_Y = 124, ST_INFO_H = 26, ST_COL_W = 216;            // таблица состояния
constexpr int ST_CLOSE_X = 318;

void drawThemeSwatch(int i) {
    const Theme& t = THEMES[i];
    int x = 16 + i * (ST_SW_W + ST_SW_GAP), y = ST_SW_Y;
    tft.fillRoundRect(x - 3, y - 3, ST_SW_W + 6, ST_SW_H + 6, 9, i == themeIdx ? C_ACCENT : C_BG);   // рамка выбранной
    tft.fillRoundRect(x, y, ST_SW_W, ST_SW_H, 7, t.bg);
    tft.fillRoundRect(x + 6, y + 6, ST_SW_W - 12, 12, 4, t.card);          // «карточка»
    tft.fillRect(x + 10, y + 10, 18, 4, t.text);                          // «текст»
    tft.fillSmoothCircle(x + 14, y + 29, 5, t.accent, t.bg);              // акцент, хорошо, плохо
    tft.fillSmoothCircle(x + 26, y + 29, 5, t.good, t.bg);
    tft.fillSmoothCircle(x + 38, y + 29, 5, t.bad, t.bg);
    if (!t.light) tft.drawRoundRect(x, y, ST_SW_W, ST_SW_H, 7, C_LINE);  // тёмные образцы не сливались с фоном
}

void infoCell(int col, int row, const char* label, const char* val) {
    int x = 16 + col * (ST_COL_W + 16), y = ST_INFO_Y + row * ST_INFO_H;
    txt(label, x, y, F_S, C_TEXT2, C_BG);
    useFont(F_S);
    txt(val, x + ST_COL_W, y, F_S, col == 1 && row == 3 ? C_ACCENT : C_TEXT,
        C_BG, TR_DATUM, ST_COL_W - tft.textWidth(label) - 4);
}

void drawSettingsInfo() {
    char b[48];
    snprintf(b, sizeof(b), "%u КБ", (unsigned)(ESP.getFreeHeap() / 1024));
    infoCell(0, 0, "Свободно RAM", b);
    snprintf(b, sizeof(b), "%u КБ", (unsigned)(ESP.getMaxFreeBlockSize() / 1024));
    infoCell(0, 1, "Макс. блок", b);
    snprintf(b, sizeof(b), "%u %%", (unsigned)ESP.getHeapFragmentation());
    infoCell(0, 2, "Фрагментация", b);
    infoCell(0, 3, "Чип", "нет датчика");          // у ESP8266 внутреннего датчика нет
    snprintf(b, sizeof(b), "%u МГц", (unsigned)ESP.getCpuFreqMHz());
    infoCell(0, 4, "Процессор", b);

    if (WiFi.status() == WL_CONNECTED) snprintf(b, sizeof(b), "%d дБм", (int)WiFi.RSSI());
    else strlcpy(b, "нет связи", sizeof(b));
    infoCell(1, 0, "Wi-Fi", b);
    infoCell(1, 1, "IP", WiFi.localIP().toString().c_str());
    char up[32];
    fmtUptime((long)(millis() / 1000), up, sizeof(up));
    infoCell(1, 2, "Работают", up);
    infoCell(1, 3, "Прошивка", FW_FULL);
    static const char* const RST[] = {"питание", "сторож (аппар.)", "сбой", "сторож (прогр.)",
                                      "перезагрузка", "сон", "кнопка RST"};
    uint32_t r = ESP.getResetInfoPtr()->reason;
    infoCell(1, 4, "Старт", r < 7 ? RST[r] : "?");
}

void drawSettingsButtons() {
    calButton(16, N_BTN_Y, ST_CLOSE_X - 8 - 16, N_BTN_H, "Перезагрузить часы", C_BTN, C_BAD, F_S);
    calButton(ST_CLOSE_X, N_BTN_Y, W - 16 - ST_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawSettings(bool full) {
    if (full) {
        tft.fillScreen(C_BG);
        drawMenuItemIcon(MI_SETTINGS, 30, 24, C_BG);
        txt("Настройки", 54, 10, F_M, C_TEXT);
        char b[64];
        snprintf(b, sizeof(b), "Тема: %s", THEMES[themeIdx].name);
        txt(b, W - 16, 15, F_S, C_TEXT2, C_BG, TR_DATUM);
        tft.drawFastVLine(CX, ST_INFO_Y, 5 * ST_INFO_H - 4, C_LINE);
        for (int i = 0; i < THEME_COUNT; i++) drawThemeSwatch(i);
        drawSettingsInfo();
        drawSettingsButtons();
        if (st.confirm) drawConfirmDialog("Перезагрузить часы?", "Экран погаснет", "на несколько секунд.");
        st.lastInfo = millis();
    } else if (!st.confirm && millis() - st.lastInfo > 2000) {   // RAM, Wi-Fi, время работы — живые
        st.lastInfo = millis();
        drawSettingsInfo();
    }
}

void openSettings() {
    st.open = true;
    st.confirm = false;
    drawCurrent(true);
}

void closeSettings() {
    st.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void settingsTouch(int x, int y) {
    if (st.confirm) {                         // диалог: «Перезагрузить» или что угодно — отмена
        st.confirm = false;
        if (dialogOkHit(x, y)) {
            tft.fillScreen(C_BG);
            txt("Перезагружаюсь…", CX, H / 2 - 12, F_M, C_TEXT, C_BG, TC_DATUM);
            pause(300);
            ESP.restart();
        }
        drawCurrent(true);
        return;
    }
    if (y >= ST_SW_Y - 6 && y < ST_SW_Y + ST_SW_H + 6) {   // образцы тем
        int i = (x - 16 + ST_SW_GAP / 2) / (ST_SW_W + ST_SW_GAP);
        if (x >= 14 && i >= 0 && i < THEME_COUNT && i != themeIdx) {
            applyTheme(i);
            saveTheme();
            drawCurrent(true);
        }
        return;
    }
    if (y < N_BTN_Y - 6) return;
    if (x >= ST_CLOSE_X) return closeSettings();
    st.confirm = true;
    drawConfirmDialog("Перезагрузить часы?", "Экран погаснет", "на несколько секунд.");
}

// =====================================================================
//  Экран "До Нового года": градиентное небо, ёлка с мерцающими игрушками
// =====================================================================
constexpr int DIG_W = 56, DIG_H = 100, DIG_T = 11;   // праздничный счётчик
constexpr uint16_t NY_TOP = RGB(9, 18, 45), NY_BOTTOM = RGB(22, 69, 84);
constexpr uint16_t NY_GOLD = RGB(255, 200, 60), NY_SNOW = RGB(235, 240, 255);
// Небо всегда тёмное — текст светлый при любой теме
constexpr uint16_t NY_TEXT = 0xFFFF, NY_TEXT2 = GREY5(20), NY_DIM = GREY5(11);
constexpr int NY_TREE_X = 390;

uint16_t nyBg(int y) { return lerp565(NY_TOP, NY_BOTTOM, constrain(y, 0, H - 1) * 256 / (H - 1)); }

void nyRect(int x, int y, int w, int h) {   // восстановить фон-градиент в прямоугольнике
    for (int yy = y; yy < y + h; yy++) tft.drawFastHLine(x, yy, w, nyBg(yy));
}

void nyText(const char* s, int x, int y, FontId f, uint16_t c, uint8_t datum = TL_DATUM) {
    useFont(f);
    txt(s, x, y, f, c, nyBg(y + tft.fontHeight() / 2), datum, 0, false);
}

void drawStar(int cx, int cy, int ro, int ri, uint16_t c) {
    float px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float a = -PI / 2 + i * PI / 5;
        int r = (i % 2) ? ri : ro;
        px[i] = cx + cosf(a) * r;
        py[i] = cy + sinf(a) * r;
    }
    for (int i = 0; i < 10; i++) {
        int j = (i + 1) % 10;
        tft.fillTriangle(cx, cy, px[i], py[i], px[j], py[j], c);
    }
}

struct NyOrnament { int16_t x, y; uint8_t r; };
const NyOrnament NY_ORN[] = {
    {378, 96, 4}, {402, 104, 4}, {364, 146, 5}, {392, 154, 4}, {416, 160, 5},
    {350, 200, 5}, {378, 212, 4}, {404, 206, 5}, {430, 222, 4}, {362, 232, 4}, {398, 236, 5},
};
const uint16_t NY_COLORS[] = {RGB(255, 70, 70), RGB(255, 200, 60), RGB(80, 170, 255),
                              RGB(255, 120, 200), RGB(250, 250, 250), RGB(120, 255, 140)};
struct NyFlake { int16_t x, y; uint8_t s; };
const NyFlake NY_FLAKES[] = {
    {290, 22, 4}, {290, 70, 3}, {312, 30, 5}, {462, 34, 4}, {458, 120, 3}, {320, 150, 4},
    {270, 180, 3}, {292, 210, 4}, {250, 226, 3}, {470, 250, 4}, {300, 270, 3}, {20, 296, 3}, {150, 300, 4},
};

void drawFlake(const NyFlake& f, uint16_t c) {
    tft.drawLine(f.x - f.s, f.y, f.x + f.s, f.y, c);
    tft.drawLine(f.x, f.y - f.s, f.x, f.y + f.s, c);
    tft.drawLine(f.x - f.s * 2 / 3, f.y - f.s * 2 / 3, f.x + f.s * 2 / 3, f.y + f.s * 2 / 3, c);
    tft.drawLine(f.x - f.s * 2 / 3, f.y + f.s * 2 / 3, f.x + f.s * 2 / 3, f.y - f.s * 2 / 3, c);
}

void drawTree() {
    const uint16_t dark = RGB(18, 100, 48), light = RGB(40, 150, 70);
    struct Tier { int apex, base, hw; } tiers[] = {{46, 112, 42}, {80, 176, 62}, {126, 244, 84}};
    tft.fillEllipse(NY_TREE_X, 288, 96, 16, NY_SNOW);                  // сугроб
    tft.fillRect(NY_TREE_X - 10, 238, 20, 40, RGB(110, 70, 30));        // ствол
    for (auto& t : tiers) {
        tft.fillTriangle(NY_TREE_X, t.apex, NY_TREE_X - t.hw, t.base, NY_TREE_X + t.hw, t.base, dark);
        tft.fillTriangle(NY_TREE_X, t.apex + 6, NY_TREE_X - t.hw / 3, t.base - 4, NY_TREE_X + t.hw - 8, t.base - 4, light);
    }
    drawStar(NY_TREE_X, 36, 15, 6, NY_GOLD);
}

// ---------------------------------------------------------------------
//  Праздничные украшения главного экрана. Всё рисуется в свободных местах: полоса над
//  цифрами (гирлянда / флажки / лента), по бокам от часов под кнопками (игрушки, цветы,
//  флаги, шарики), нижние углы; поздравление — в строке состояния.
// ---------------------------------------------------------------------
// Шуточные праздники: дата → украшение
// d > 0 — фиксированная дата; d == 0 — «nth-й день недели wday месяца» (+ off дней),
// wday: 0 — воскресенье … 6 — суббота
struct FunDay { uint8_t m, d; Decor dec; uint8_t nth, wday; int8_t off; };
const FunDay FUN_DAYS[] = {
    {1, 18, DEC_SNOWMAN}, {1, 21, DEC_HUGS}, {1, 25, DEC_NONET}, {1, 28, DEC_BRICKS},
    {2, 2, DEC_GROUNDHOG}, {2, 18, DEC_BATTERY}, {3, 1, DEC_CATS}, {3, 14, DEC_PI},
    {4, 1, DEC_LAUGH}, {5, 4, DEC_STARWARS}, {5, 25, DEC_TOWEL}, {6, 13, DEC_LADYBUG},
    {6, 21, DEC_SELFIE}, {7, 2, DEC_UFO}, {7, 11, DEC_CHOCO}, {7, 17, DEC_EMOJI}, {8, 5, DEC_TRAFFIC},
    {8, 8, DEC_CATS}, {8, 13, DEC_LEFTY}, {8, 19, DEC_TELNYASHKA}, {8, 20, DEC_LAZY}, {8, 26, DEC_DOG},
    {9, 0, DEC_BEARD, 1, 6}, {9, 11, DEC_GLASS}, {9, 19, DEC_PIRATE}, {10, 0, DEC_SMILE, 1, 5},
    {10, 0, DEC_EGG, 2, 5}, {10, 18, DEC_TIE}, {10, 27, DEC_TEDDY}, {10, 31, DEC_PUMPKIN},
    {11, 1, DEC_COFFEE}, {11, 17, DEC_BLACKCAT}, {11, 18, DEC_DEDMOROZ}, {11, 0, DEC_RECORD, 3, 4},
    {11, 0, DEC_SHOPPING, 4, 4, 1}, {12, 5, DEC_NINJA}, {12, 7, DEC_SLEEP}, {12, 24, DEC_MITTEN},
    {12, 27, DEC_PAPERFLAKE},
};

// День месяца для «nth-го дня недели» (1-я суббота, 3-й четверг…)
int nthWeekday(int year, int month, int nth, int wday) {
    struct tm t = {};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = 1;
    t.tm_hour = 12;
    mktime(&t);                                       // заполнит tm_wday для 1-го числа
    return 1 + (wday - t.tm_wday + 7) % 7 + (nth - 1) * 7;
}

Decor decorToday() {
#if HOLIDAY_DEBUG
    if (holidayDbg) return holidayDbg < DEC_COUNT ? (Decor)holidayDbg : DEC_NONE;
#endif
#if DECOR_TEST
    return (Decor)DECOR_TEST;
#else
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    int m = t.tm_mon + 1, d = t.tm_mday;
    if ((DECOR_ENABLED & 1) && (((XMAS_DATES & 1) && m == 1 && d == 7) || ((XMAS_DATES & 2) && m == 12 && d == 25)))
        return DEC_XMAS;
    if ((DECOR_ENABLED & 2) && m == 3 && d == 8) return DEC_MAR8;
    if ((DECOR_ENABLED & 4) && m == 5 && d == 1) return DEC_MAY1;
    if ((DECOR_ENABLED & 8) && m == 5 && d == 9) return DEC_MAY9;
    if ((DECOR_ENABLED & 16) && m == 6 && d == 12) return DEC_RUSSIA;
    if ((DECOR_ENABLED & 32) && m == 8 && d == 24) return DEC_UKRAINE;
    if (DECOR_ENABLED & 64)
        for (const auto& f : FUN_DAYS) {
            if (f.m != m) continue;
            int day = f.d ? f.d : nthWeekday(t.tm_year + 1900, m, f.nth, f.wday) + f.off;
            if (day == d) return f.dec;
        }
    return DEC_NONE;
#endif
}

const char* decorGreeting(Decor d) {
    switch (d) {
        case DEC_XMAS:    return "· С Рождеством Христовым! ·";
        case DEC_MAR8:    return "· С 8 Марта! ·";
        case DEC_MAY1:    return "· Мир! Труд! Май! ·";
        case DEC_MAY9:    return "· С Днём Победы! ·";
        case DEC_RUSSIA:  return "· С Днём России! ·";
        case DEC_UKRAINE: return "· С Днём независимости Украины! ·";
        case DEC_SNOWMAN:   return "· Всемирный день снеговика! ·";
        case DEC_HUGS:      return "· День объятий — обнимитесь! ·";
        case DEC_NONET:     return "· День без интернета. Держитесь! ·";
        case DEC_BRICKS:    return "· Международный день ЛЕГО ·";
        case DEC_GROUNDHOG: return "· День сурка. Опять? ·";
        case DEC_BATTERY:   return "· День батарейки — подзарядитесь! ·";
        case DEC_CATS:      return "· День кошек! Мяу! ·";
        case DEC_PI:        return "· День числа Пи: 3,14159… ·";
        case DEC_LAUGH:     return "· С Днём смеха! ·";
        case DEC_STARWARS:  return "· С Днём Звёздных войн! ·";
        case DEC_TOWEL:     return "· День полотенца. Не забудьте его! ·";
        case DEC_LADYBUG:   return "· День божьих коровок ·";
        case DEC_SELFIE:    return "· День селфи — улыбочку! ·";
        case DEC_UFO:       return "· Всемирный день НЛО. Они рядом ·";
        case DEC_CHOCO:     return "· Всемирный день шоколада ·";
        case DEC_EMOJI:     return "· Всемирный день эмоджи ·";
        case DEC_TRAFFIC:   return "· Международный день светофора ·";
        case DEC_LEFTY:     return "· Международный день левшей ·";
        case DEC_TELNYASHKA:return "· С днём рождения, тельняшка! ·";
        case DEC_LAZY:      return "· Всемирный день лени. Не вставайте ·";
        case DEC_DOG:       return "· День благодарности собаке ·";
        case DEC_BEARD:     return "· Всемирный день бороды ·";
        case DEC_GLASS:     return "· День гранёного стакана ·";
        case DEC_PIRATE:    return "· День смайлика и пиратов. Йо-хо-хо! ·";
        case DEC_SMILE:     return "· Всемирный день улыбки :-) ·";
        case DEC_EGG:       return "· Всемирный день яйца ·";
        case DEC_TIE:       return "· День галстука и конфет ·";
        case DEC_TEDDY:     return "· День плюшевого мишки ·";
        case DEC_PUMPKIN:   return "· Тыквенный спас ·";
        case DEC_COFFEE:    return "· День гадания на кофейной гуще ·";
        case DEC_BLACKCAT:  return "· День чёрных котов ·";
        case DEC_DEDMOROZ:  return "· С днём рождения, Дед Мороз! ·";
        case DEC_RECORD:    return "· Всемирный день рекордов ·";
        case DEC_SHOPPING:  return "· Чёрная пятница. Держите кошелёк ·";
        case DEC_NINJA:     return "· День ниндзя ·";
        case DEC_SLEEP:     return "· День любителей поспать. Zzz… ·";
        case DEC_MITTEN:    return "· День варежки ·";
        case DEC_PAPERFLAKE:return "· День снежинок из бумаги ·";
        default:          return "";
    }
}

const char* decorName(uint8_t i) {          // для отладки праздников
    static const char* const N[] = {"по календарю", "Рождество", "8 Марта", "1 Мая", "9 Мая", "День России",
        "Украина", "снеговик", "объятия", "без интернета", "ЛЕГО", "сурок", "батарейка", "кошки", "число Пи",
        "смех", "Звёздные войны", "полотенце", "божьи коровки", "селфи", "НЛО", "шоколад", "эмоджи", "светофор",
        "левши", "тельняшка", "лень", "собака", "борода", "гранёный стакан", "пираты", "улыбка", "яйцо",
        "галстук", "мишка", "тыква", "кофе", "чёрный кот", "Дед Мороз", "рекорды", "чёрная пятница",
        "ниндзя", "поспать", "варежка", "бумажные снежинки"};
    if (i < DEC_COUNT) return N[i];
    return i == DEC_COUNT ? "31 декабря" : "1 января";
}

// ---------- общая разметка: полоса сверху между кнопками ----------
constexpr int XG_X0 = 58, XG_X1 = 422, XG_SPANS = 6;
constexpr int XG_SAG = 5, XG_PER_SPAN = 3;
constexpr int XG_BULBS = XG_SPANS * XG_PER_SPAN;
constexpr int DEC_LX = 28, DEC_RX = 452;              // оси левого и правого украшения

void garlandWire(uint16_t c) {                         // провисающий провод между крючками
    float span = (float)(XG_X1 - XG_X0) / XG_SPANS;
    for (int s = 0; s < XG_SPANS; s++) {
        int px = XG_X0 + (int)(span * s), py = 1;
        for (int k = 1; k <= 12; k++) {
            float tt = k / 12.0f;
            int x = XG_X0 + (int)(span * (s + tt)), y = 1 + (int)(XG_SAG * sinf(PI * tt));
            tft.drawLine(px, py, x, y, c);
            px = x;
            py = y;
        }
    }
}

void garlandPos(int i, int& x, int& y) {
    float span = (float)(XG_X1 - XG_X0) / XG_SPANS;
    int s = i / XG_PER_SPAN, k = i % XG_PER_SPAN;
    float tt = (k + 1) / (float)(XG_PER_SPAN + 1);
    x = XG_X0 + (int)(span * (s + tt));
    y = 1 + (int)(XG_SAG * sinf(PI * tt)) + 4;
}

void hangThread(int x, int top, int len) { tft.drawFastVLine(x, top, len, RGB(200, 170, 90)); }

// ---------- Рождество ----------
void xmasBulb(int i, uint16_t c) {
    int x, y;
    garlandPos(i, x, y);
    tft.fillRect(x - 1, y - 4, 3, 2, RGB(150, 150, 150));
    tft.fillSmoothCircle(x, y, 3, c, C_BG);
}

void xmasBall(int cx, int cy, int r, uint16_t c) {
    tft.fillRect(cx - 3, cy - r - 4, 7, 5, RGB(210, 180, 90));
    tft.fillSmoothCircle(cx, cy, r, c, C_BG);
    tft.fillSmoothCircle(cx - r / 3, cy - r / 3, max(2, r / 4), lerp565(c, 0xFFFF, 170), c);
}

// ---------- цветы (8 Марта) ----------
void smallFlower(int x, int y, uint16_t petal) {
    for (int k = 0; k < 5; k++) {
        float a = k * 2 * PI / 5;
        tft.fillSmoothCircle(x + cosf(a) * 3, y + sinf(a) * 3, 2, petal, C_BG);
    }
    tft.fillSmoothCircle(x, y, 2, RGB(255, 210, 60), petal);
}

void tulip(int x, int bloomY, int stemLen, uint16_t c) {
    tft.drawWideLine(x, bloomY + 6, x, bloomY + stemLen, 3, RGB(60, 150, 70), C_BG);           // стебель
    tft.fillTriangle(x, bloomY + stemLen - 8, x - 10, bloomY + 18, x - 2, bloomY + stemLen - 14, RGB(60, 150, 70));   // лист
    tft.fillTriangle(x, bloomY + stemLen - 18, x + 10, bloomY + 26, x + 2, bloomY + stemLen - 22, RGB(60, 150, 70));
    tft.fillSmoothCircle(x, bloomY + 4, 9, c, C_BG);                                            // бутон
    tft.fillTriangle(x - 9, bloomY + 4, x - 7, bloomY - 9, x - 1, bloomY + 2, c);                // лепестки-зубчики
    tft.fillTriangle(x - 4, bloomY + 2, x, bloomY - 11, x + 4, bloomY + 2, c);
    tft.fillTriangle(x + 9, bloomY + 4, x + 7, bloomY - 9, x + 1, bloomY + 2, c);
    tft.drawLine(x - 3, bloomY - 2, x - 3, bloomY + 9, lerp565(c, 0, 90));                      // объём
}

// ---------- флажки (1 Мая, День России, Украины) ----------
void bunting(const uint16_t* cols, int n) {
    garlandWire(RGB(150, 150, 150));
    const int cnt = 15;
    float step = (float)(XG_X1 - XG_X0 - 16) / (cnt - 1);
    for (int i = 0; i < cnt; i++) {
        int x = XG_X0 + 8 + (int)(step * i);
        float tt = fmodf((x - XG_X0) / ((float)(XG_X1 - XG_X0) / XG_SPANS), 1.0f);
        int y = 1 + (int)(XG_SAG * sinf(PI * tt));
        tft.fillTriangle(x - 7, y, x + 7, y, x, y + 10, cols[i % n]);
    }
}

// Флаг на древке, колышется: полосы сверху вниз, phase — фаза волны
void wavingFlag(int poleX, int top, const uint16_t* stripes, int n, float phase) {
    const int fw = 34, fh = 22;
    tft.fillRect(poleX + 1, top - 3, fw + 1, fh + 7, C_BG);               // стереть прошлое положение
    tft.drawWideLine(poleX, top - 4, poleX, top + 70, 2.5f, RGB(170, 140, 90), C_BG);   // древко
    tft.fillSmoothCircle(poleX, top - 5, 2, RGB(230, 200, 90), C_BG);
    for (int c = 0; c < fw; c++) {
        int off = (int)lroundf(sinf(phase + c * 0.28f) * 2.2f * c / fw);
        for (int k = 0; k < n; k++) {
            int y0 = top + off + k * fh / n, y1 = top + off + (k + 1) * fh / n;
            tft.drawFastVLine(poleX + 2 + c, y0, y1 - y0, stripes[k]);
        }
    }
}

// ---------- воздушный шарик (1 Мая) ----------
void balloon(int cx, int cy, uint16_t c) {
    tft.fillRect(cx - 14, cy - 18, 29, 60, C_BG);                              // стереть прошлое
    tft.fillEllipse(cx, cy, 11, 14, c);
    tft.fillSmoothCircle(cx - 4, cy - 6, 3, lerp565(c, 0xFFFF, 160), c);       // блик
    tft.fillTriangle(cx, cy + 13, cx - 3, cy + 18, cx + 3, cy + 18, c);        // узелок
    int px = cx, py = cy + 18;
    for (int k = 1; k <= 8; k++) {                                             // ниточка волной
        int x = cx + (int)(sinf(k * 0.9f) * 2), y = cy + 18 + k * 3;
        tft.drawLine(px, py, x, y, RGB(200, 200, 200));
        px = x;
        py = y;
    }
}

// ---------- 9 Мая ----------
void stGeorgeRibbon() {                                // георгиевская лента над цифрами
    const uint16_t orange = RGB(240, 140, 20), black = RGB(20, 20, 20);
    const int y0 = 1;
    for (int k = 0; k < 5; k++)
        tft.fillRect(XG_X0, y0 + k * 2, XG_X1 - XG_X0, 2, (k % 2) ? black : orange);
    tft.drawFastHLine(XG_X0, y0 + 10, XG_X1 - XG_X0, orange);
}

void carnation(int x, int bloomY, int stemLen) {
    tft.drawWideLine(x, bloomY + 6, x - 2, bloomY + stemLen, 2.5f, RGB(60, 140, 70), C_BG);
    tft.fillTriangle(x - 1, bloomY + 30, x - 11, bloomY + 22, x - 2, bloomY + 36, RGB(60, 140, 70));
    tft.fillSmoothCircle(x, bloomY, 9, RGB(200, 20, 40), C_BG);
    for (int k = 0; k < 8; k++) {                      // рваные края лепестков
        float a = k * PI / 4;
        tft.fillSmoothCircle(x + cosf(a) * 8, bloomY + sinf(a) * 7 - 2, 3, RGB(230, 40, 60), C_BG);
    }
    tft.fillTriangle(x - 4, bloomY + 8, x + 4, bloomY + 8, x, bloomY + 16, RGB(60, 140, 70));   // чашечка
}


// ---------- шуточные праздники: по иконке слева и справа от часов + конфетти сверху ----------
constexpr int FUN_Y = 96;                                // центр иконок по вертикали
const uint16_t CONFETTI[] = {RGB(255, 80, 80), RGB(255, 210, 60), RGB(90, 200, 255), RGB(255, 120, 230),
                             RGB(130, 255, 150), RGB(255, 150, 60), RGB(190, 140, 255)};

void confettiStrip(bool all) {                           // разноцветные квадратики на проводке
    for (int i = 0; i < XG_BULBS; i++) {
        if (!all && random(3)) continue;
        int x, y;
        garlandPos(i, x, y);
        tft.fillRect(x - 3, y - 3, 6, 6, CONFETTI[random(sizeof(CONFETTI) / sizeof(CONFETTI[0]))]);
    }
}

void iconClear(int cx) { tft.fillRect(cx - 26, FUN_Y - 48, 53, 100, C_BG); }

void snowman(int cx) {
    const uint16_t w = RGB(240, 245, 255);
    tft.fillSmoothCircle(cx, FUN_Y + 26, 15, w, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y + 2, 11, w, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y - 16, 8, w, C_BG);
    tft.fillRect(cx - 7, FUN_Y - 30, 14, 9, RGB(30, 30, 30));               // шляпа
    tft.fillRect(cx - 10, FUN_Y - 22, 20, 2, RGB(30, 30, 30));
    tft.fillCircle(cx - 3, FUN_Y - 18, 1, 0);
    tft.fillCircle(cx + 3, FUN_Y - 18, 1, 0);
    tft.fillTriangle(cx, FUN_Y - 15, cx + 9, FUN_Y - 13, cx, FUN_Y - 12, RGB(255, 140, 30));   // морковка
    for (int k = 0; k < 3; k++) tft.fillCircle(cx, FUN_Y - 3 + k * 6, 1, RGB(30, 30, 30));
    tft.fillRect(cx - 10, FUN_Y - 9, 20, 3, RGB(220, 40, 60));             // шарф
}

void heart(int cx, int cy, int r, uint16_t c) {
    tft.fillSmoothCircle(cx - r / 2, cy - r / 4, r / 2 + 1, c, C_BG);
    tft.fillSmoothCircle(cx + r / 2, cy - r / 4, r / 2 + 1, c, C_BG);
    tft.fillTriangle(cx - r, cy, cx + r, cy, cx, cy + r, c);
}

void noInternet(int cx) {
    drawGlobe(cx, FUN_Y, 16, C_TEXT2, C_BG);
    tft.drawSmoothCircle(cx, FUN_Y, 21, RGB(230, 50, 50), C_BG);
    tft.drawSmoothCircle(cx, FUN_Y, 20, RGB(230, 50, 50), C_BG);
    tft.drawWideLine(cx - 14, FUN_Y - 14, cx + 14, FUN_Y + 14, 3, RGB(230, 50, 50), C_BG);
}

void toyBrick(int x, int y, int w, uint16_t c) {         // кубик конструктора с пупырышками
    for (int k = 0; k < w / 10; k++) tft.fillRoundRect(x + 3 + k * 10, y - 4, 6, 5, 1, c);
    tft.fillRoundRect(x, y, w, 14, 2, c);
    tft.drawFastHLine(x + 1, y + 13, w - 2, lerp565(c, 0, 80));
}

void groundhog(int cx) {
    const uint16_t fur = RGB(150, 100, 60), belly = RGB(200, 160, 110);
    tft.fillEllipse(cx, FUN_Y + 18, 14, 20, fur);
    tft.fillEllipse(cx, FUN_Y + 22, 8, 13, belly);
    tft.fillSmoothCircle(cx, FUN_Y - 8, 11, fur, C_BG);
    tft.fillSmoothCircle(cx - 8, FUN_Y - 17, 3, fur, C_BG);
    tft.fillSmoothCircle(cx + 8, FUN_Y - 17, 3, fur, C_BG);
    tft.fillCircle(cx - 4, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx + 4, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx, FUN_Y - 5, 2, RGB(60, 30, 20));
    tft.fillRect(cx - 2, FUN_Y - 2, 4, 4, 0xFFFF);                         // зубы
    tft.fillEllipse(cx, FUN_Y + 40, 22, 5, RGB(90, 60, 40));                 // норка
}

void battery(int cx, int level, uint16_t c) {            // 0..4 делений, заряжается
    tft.fillRect(cx - 6, FUN_Y - 30, 12, 5, C_TEXT2);
    tft.drawRoundRect(cx - 13, FUN_Y - 25, 26, 56, 4, C_TEXT2);
    tft.drawRoundRect(cx - 12, FUN_Y - 24, 24, 54, 3, C_TEXT2);
    for (int k = 0; k < 4; k++)
        tft.fillRect(cx - 9, FUN_Y + 18 - k * 12, 18, 10, k < level ? c : C_BG);
}

void catFace(int cx, bool blink, uint16_t fur = RGB(240, 150, 60), uint16_t eye = RGB(120, 220, 80)) {
    tft.fillTriangle(cx - 15, FUN_Y - 4, cx - 12, FUN_Y - 24, cx - 2, FUN_Y - 12, fur);
    tft.fillTriangle(cx + 15, FUN_Y - 4, cx + 12, FUN_Y - 24, cx + 2, FUN_Y - 12, fur);
    tft.fillSmoothCircle(cx, FUN_Y, 16, fur, C_BG);
    tft.fillRect(cx - 11, FUN_Y - 7, 22, 7, fur);                             // стереть прошлые глаза
    if (blink) {
        tft.drawFastHLine(cx - 9, FUN_Y - 4, 6, lerp565(fur, 0, 160));
        tft.drawFastHLine(cx + 3, FUN_Y - 4, 6, lerp565(fur, 0, 160));
    } else {
        tft.fillEllipse(cx - 6, FUN_Y - 4, 3, 4, eye);
        tft.fillEllipse(cx + 6, FUN_Y - 4, 3, 4, eye);
        tft.fillRect(cx - 6, FUN_Y - 7, 1, 6, 0);       // зрачки
        tft.fillRect(cx + 6, FUN_Y - 7, 1, 6, 0);
    }
    tft.fillTriangle(cx - 3, FUN_Y + 3, cx + 3, FUN_Y + 3, cx, FUN_Y + 6, RGB(255, 120, 150));
    for (int k = -1; k <= 1; k++) {                                           // усы
        tft.drawLine(cx - 6, FUN_Y + 6, cx - 22, FUN_Y + 3 + k * 4, C_TEXT2);
        tft.drawLine(cx + 6, FUN_Y + 6, cx + 22, FUN_Y + 3 + k * 4, C_TEXT2);
    }
}

void piSign(int cx, uint16_t c) {
    tft.drawWideLine(cx - 16, FUN_Y - 14, cx + 16, FUN_Y - 16, 4, c, C_BG);
    tft.drawWideLine(cx - 7, FUN_Y - 14, cx - 9, FUN_Y + 14, 4, c, C_BG);
    tft.drawWideLine(cx + 7, FUN_Y - 15, cx + 9, FUN_Y + 10, 4, c, C_BG);
    tft.drawWideLine(cx + 9, FUN_Y + 10, cx + 14, FUN_Y + 14, 4, c, C_BG);
    txt("3,14", cx, FUN_Y + 24, F_S, C_TEXT2, C_BG, TC_DATUM);
}

void smiley(int cx, int cy, int r, int eyes) {          // eyes: 0 — глаза, 1 — подмигивает, 2 — сердечки
    const uint16_t y = RGB(255, 210, 40), k = RGB(60, 40, 10);
    tft.fillSmoothCircle(cx, cy, r, y, C_BG);
    if (eyes == 2) {
        heart(cx - r / 3, cy - r / 4, r / 4, RGB(230, 30, 60));
        heart(cx + r / 3, cy - r / 4, r / 4, RGB(230, 30, 60));
    } else {
        tft.fillEllipse(cx - r / 3, cy - r / 4, 2, 4, k);
        if (eyes == 1) tft.drawWideLine(cx + r / 3 - 4, cy - r / 4, cx + r / 3 + 4, cy - r / 4, 2, k, y);
        else tft.fillEllipse(cx + r / 3, cy - r / 4, 2, 4, k);
    }
    tft.drawSmoothArc(cx, cy, r * 6 / 10, r * 6 / 10 - 3, 300, 359, k, y, true);   // улыбка: низ дуги
    tft.drawSmoothArc(cx, cy, r * 6 / 10, r * 6 / 10 - 3, 1, 60, k, y, true);
}

void lightSaber(int x0, int y0, int x1, int y1, uint16_t c, bool bright) {
    tft.drawWideLine(x0, y0, x1, y1, 9, lerp565(C_BG, c, bright ? 110 : 70), C_BG);   // свечение
    tft.drawWideLine(x0, y0, x1, y1, 4, lerp565(c, 0xFFFF, bright ? 150 : 90), C_BG); // клинок
    int hx = x0 + (x0 - x1) / 6, hy = y0 + (y0 - y1) / 6;                             // рукоять
    tft.drawWideLine(x0, y0, hx, hy, 6, RGB(170, 170, 180), C_BG);
}

void towel(int cx) {
    tft.drawWideLine(cx - 16, FUN_Y - 38, cx + 16, FUN_Y - 38, 3, RGB(170, 170, 180), C_BG);   // крючок-штанга
    tft.fillRoundRect(cx - 15, FUN_Y - 38, 30, 70, 3, RGB(60, 140, 255));
    for (int k = 0; k < 3; k++) tft.fillRect(cx - 15, FUN_Y + 6 + k * 7, 30, 3, RGB(255, 255, 255));
    for (int k = 0; k < 5; k++) tft.drawFastVLine(cx - 12 + k * 6, FUN_Y + 32, 4, RGB(60, 140, 255));   // бахрома
}

void ladybug(int cx, int cy, int r) {
    tft.fillSmoothCircle(cx, cy - r + 2, r / 2, RGB(30, 30, 30), C_BG);       // голова
    tft.drawLine(cx - 2, cy - r - 2, cx - 6, cy - r - 8, RGB(30, 30, 30));
    tft.drawLine(cx + 2, cy - r - 2, cx + 6, cy - r - 8, RGB(30, 30, 30));
    tft.fillSmoothCircle(cx, cy, r, RGB(220, 30, 40), C_BG);
    tft.drawFastVLine(cx, cy - r + 2, 2 * r - 3, RGB(30, 30, 30));
    const int8_t spots[][2] = {{-5, -4}, {5, -4}, {-6, 4}, {6, 4}, {-2, 8}, {2, -9}};
    for (auto& sp : spots) tft.fillCircle(cx + sp[0] * r / 12, cy + sp[1] * r / 12, max(2, r / 6), RGB(30, 30, 30));
}

void camera(int cx, bool flash) {
    iconClear(cx);                                                            // убрать прошлую вспышку
    tft.fillRoundRect(cx - 18, FUN_Y - 12, 36, 26, 4, RGB(70, 70, 80));
    tft.fillRoundRect(cx - 8, FUN_Y - 17, 14, 6, 2, RGB(70, 70, 80));
    tft.fillSmoothCircle(cx, FUN_Y + 1, 9, RGB(30, 30, 40), RGB(70, 70, 80));
    tft.fillSmoothCircle(cx, FUN_Y + 1, 5, RGB(80, 120, 200), RGB(30, 30, 40));
    tft.fillRect(cx + 10, FUN_Y - 9, 5, 3, flash ? 0xFFFF : RGB(120, 120, 120));
    if (flash) for (int k = 0; k < 6; k++) {                                  // вспышка
        float a = -PI / 2 + k * PI / 6 - PI / 4;
        tft.drawLine(cx + 13 + cosf(a) * 6, FUN_Y - 8 + sinf(a) * 6, cx + 13 + cosf(a) * 12, FUN_Y - 8 + sinf(a) * 12, 0xFFFF);
    }
}

void ufo(int cx, int dy, int light) {
    iconClear(cx);
    int cy = FUN_Y - 14 + dy;
    tft.fillTriangle(cx, cy + 4, cx - 18, cy + 50, cx + 18, cy + 50, lerp565(C_BG, RGB(255, 240, 150), 60));   // луч
    tft.fillSmoothCircle(cx, cy - 4, 8, RGB(150, 220, 255), C_BG);            // купол
    tft.fillEllipse(cx, cy + 2, 22, 7, RGB(170, 170, 190));                   // тарелка
    for (int k = 0; k < 5; k++)
        tft.fillCircle(cx - 14 + k * 7, cy + 3, 2, (k == light) ? RGB(255, 230, 60) : RGB(90, 90, 110));
}

void chocolate(int cx) {
    tft.fillRoundRect(cx - 16, FUN_Y - 30, 32, 62, 2, RGB(100, 55, 30));
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 2; c++)
            tft.drawRoundRect(cx - 14 + c * 14, FUN_Y - 28 + r * 13, 13, 12, 2, RGB(70, 35, 18));
    tft.fillRect(cx - 17, FUN_Y + 22, 34, 12, RGB(200, 30, 40));              // обёртка
    tft.fillRect(cx - 17, FUN_Y + 20, 34, 2, RGB(210, 210, 220));             // фольга
}

void trafficLight(int cx, int phase) {                   // 0 — красный, 1 — жёлтый, 2 — зелёный
    tft.fillRoundRect(cx - 12, FUN_Y - 34, 24, 70, 6, RGB(40, 40, 45));
    tft.drawFastVLine(cx, FUN_Y + 36, 16, RGB(120, 120, 130));
    const uint16_t on[] = {RGB(255, 40, 40), RGB(255, 200, 30), RGB(40, 220, 90)};
    for (int k = 0; k < 3; k++)
        tft.fillSmoothCircle(cx, FUN_Y - 22 + k * 22, 8, k == phase ? on[k] : lerp565(RGB(40, 40, 45), on[k], 50), RGB(40, 40, 45));
}


// ---------- шуточные праздники второй половины года ----------
const uint16_t SKIN = RGB(250, 205, 165);

void pencil(int cx) {
    tft.fillRect(cx - 5, FUN_Y - 26, 10, 44, RGB(255, 200, 40));
    tft.drawFastVLine(cx - 2, FUN_Y - 26, 44, RGB(230, 170, 20));
    tft.drawFastVLine(cx + 2, FUN_Y - 26, 44, RGB(230, 170, 20));
    tft.fillRoundRect(cx - 5, FUN_Y - 38, 10, 8, 2, RGB(255, 140, 160));      // ластик
    tft.fillRect(cx - 5, FUN_Y - 31, 10, 5, RGB(180, 180, 190));              // обойма
    tft.fillTriangle(cx - 5, FUN_Y + 18, cx + 5, FUN_Y + 18, cx, FUN_Y + 32, RGB(230, 190, 140));
    tft.fillTriangle(cx - 2, FUN_Y + 27, cx + 2, FUN_Y + 27, cx, FUN_Y + 32, RGB(40, 40, 40));
}

void telnyashka(int cx) {
    const uint16_t b = RGB(20, 40, 140), w = RGB(245, 245, 250);
    for (int y = FUN_Y - 20; y < FUN_Y + 26; y++) {
        uint16_t c = ((y - FUN_Y) / 3) % 2 ? b : w;
        tft.drawFastHLine(cx - 14, y, 29, c);                                  // корпус
        if (y < FUN_Y - 4) tft.drawFastHLine(cx - 25, y, 11, c), tft.drawFastHLine(cx + 15, y, 11, c);   // рукава
    }
    tft.fillSmoothCircle(cx, FUN_Y - 21, 6, C_BG, w);                          // ворот
}

void sleepyMoon(int cx, int step) {
    iconClear(cx);
    tft.fillSmoothCircle(cx - 4, FUN_Y + 8, 16, RGB(255, 220, 90), C_BG);
    tft.fillSmoothCircle(cx + 4, FUN_Y + 2, 14, C_BG, RGB(255, 220, 90));      // серп
    const char* z[] = {"z", "Z", "Z"};
    for (int k = 0; k < 3; k++) {
        int dy = (step + k * 3) % 9;                                           // «Z» всплывают
        txt(z[k], cx + 2 + k * 7, FUN_Y - 14 - k * 10 - dy, F_S, C_TEXT2, C_BG);
    }
}

void dogFace(int cx, bool tongue) {
    const uint16_t fur = RGB(220, 180, 120), ear = RGB(140, 90, 50);
    tft.fillEllipse(cx - 15, FUN_Y + 2, 6, 14, ear);
    tft.fillEllipse(cx + 15, FUN_Y + 2, 6, 14, ear);
    tft.fillSmoothCircle(cx, FUN_Y, 14, fur, C_BG);
    tft.fillEllipse(cx, FUN_Y + 7, 8, 6, RGB(240, 220, 190));
    tft.fillCircle(cx - 5, FUN_Y - 4, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 4, 2, 0);
    tft.fillEllipse(cx, FUN_Y + 3, 4, 3, RGB(30, 20, 20));
    tft.fillRect(cx - 3, FUN_Y + 12, 7, 8, C_BG);
    if (tongue) tft.fillRoundRect(cx - 3, FUN_Y + 11, 7, 8, 3, RGB(240, 100, 120));
}

void beardFace(int cx) {
    const uint16_t hair = RGB(120, 70, 30);
    tft.fillSmoothCircle(cx, FUN_Y - 8, 13, SKIN, C_BG);
    tft.fillEllipse(cx, FUN_Y + 8, 15, 16, hair);                              // борода
    tft.fillEllipse(cx, FUN_Y - 1, 9, 3, hair);                                 // усы
    tft.fillSmoothCircle(cx, FUN_Y - 17, 10, hair, C_BG);                      // макушка
    tft.fillRect(cx - 10, FUN_Y - 17, 20, 6, SKIN);
    tft.fillCircle(cx - 5, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 10, 2, 0);
}

void facetedGlass(int cx) {
    const uint16_t edge = RGB(200, 220, 230);
    tft.fillTriangle(cx - 14, FUN_Y - 26, cx + 14, FUN_Y - 26, cx - 11, FUN_Y + 26, lerp565(C_BG, edge, 50));
    tft.fillTriangle(cx + 14, FUN_Y - 26, cx + 11, FUN_Y + 26, cx - 11, FUN_Y + 26, lerp565(C_BG, edge, 50));
    tft.fillTriangle(cx - 13, FUN_Y - 8, cx + 13, FUN_Y - 8, cx - 11, FUN_Y + 24, RGB(190, 110, 30));   // чай
    tft.fillTriangle(cx + 13, FUN_Y - 8, cx + 11, FUN_Y + 24, cx - 11, FUN_Y + 24, RGB(190, 110, 30));
    for (int k = -2; k <= 2; k++) tft.drawLine(cx + k * 6, FUN_Y - 26, cx + k * 5, FUN_Y + 26, edge);   // грани
    tft.drawFastHLine(cx - 14, FUN_Y - 26, 29, edge);
    tft.fillRect(cx - 12, FUN_Y + 24, 25, 4, edge);
}

void pirateFace(int cx) {
    smiley(cx, FUN_Y + 4, 17, 0);
    tft.fillSmoothCircle(cx + 6, FUN_Y, 5, RGB(20, 20, 20), RGB(255, 210, 40));                     // повязка
    tft.drawLine(cx - 16, FUN_Y - 8, cx + 16, FUN_Y + 2, RGB(20, 20, 20));
    tft.fillRect(cx - 17, FUN_Y - 16, 34, 7, RGB(200, 30, 40));                                     // бандана
    tft.fillTriangle(cx + 15, FUN_Y - 14, cx + 24, FUN_Y - 6, cx + 22, FUN_Y - 16, RGB(200, 30, 40));
}

void friedEgg(int cx) {
    const uint16_t w = RGB(250, 250, 245);
    tft.fillSmoothCircle(cx - 6, FUN_Y + 2, 13, w, C_BG);
    tft.fillSmoothCircle(cx + 8, FUN_Y - 4, 11, w, C_BG);
    tft.fillSmoothCircle(cx + 4, FUN_Y + 10, 10, w, C_BG);
    tft.fillSmoothCircle(cx + 1, FUN_Y + 1, 8, RGB(255, 180, 20), w);
    tft.fillSmoothCircle(cx - 2, FUN_Y - 2, 2, RGB(255, 240, 180), RGB(255, 180, 20));
}

void necktie(int cx) {
    const uint16_t c = RGB(200, 30, 50), st = RGB(250, 200, 60);
    tft.fillRect(cx - 9, FUN_Y - 34, 18, 6, RGB(240, 240, 245));                // воротник
    tft.fillTriangle(cx - 6, FUN_Y - 28, cx + 6, FUN_Y - 28, cx, FUN_Y - 20, c); // узел
    tft.fillTriangle(cx, FUN_Y - 22, cx - 10, FUN_Y + 22, cx + 10, FUN_Y + 22, c);
    tft.fillTriangle(cx - 10, FUN_Y + 22, cx + 10, FUN_Y + 22, cx, FUN_Y + 32, c);
    for (int k = 0; k < 4; k++) tft.drawLine(cx - 8, FUN_Y - 6 + k * 9, cx + 8, FUN_Y - 12 + k * 9, st);
}

void candy(int cx) {
    const uint16_t c = RGB(240, 60, 120);
    tft.fillTriangle(cx - 12, FUN_Y, cx - 26, FUN_Y - 10, cx - 26, FUN_Y + 10, RGB(255, 170, 200));
    tft.fillTriangle(cx + 12, FUN_Y, cx + 26, FUN_Y - 10, cx + 26, FUN_Y + 10, RGB(255, 170, 200));
    tft.fillEllipse(cx, FUN_Y, 15, 11, c);
    for (int k = -1; k <= 1; k++) tft.drawWideLine(cx - 6 + k * 8, FUN_Y + 9, cx + 2 + k * 8, FUN_Y - 9, 2, 0xFFFF, c);
}

void teddy(int cx) {
    const uint16_t fur = RGB(170, 110, 60), m = RGB(230, 190, 140);
    tft.fillSmoothCircle(cx - 12, FUN_Y - 12, 6, fur, C_BG);
    tft.fillSmoothCircle(cx + 12, FUN_Y - 12, 6, fur, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y, 15, fur, C_BG);
    tft.fillSmoothCircle(cx - 12, FUN_Y - 12, 3, m, fur);
    tft.fillSmoothCircle(cx + 12, FUN_Y - 12, 3, m, fur);
    tft.fillEllipse(cx, FUN_Y + 6, 7, 6, m);
    tft.fillCircle(cx - 5, FUN_Y - 3, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 3, 2, 0);
    tft.fillEllipse(cx, FUN_Y + 3, 3, 2, RGB(40, 25, 20));
    heart(cx, FUN_Y + 28, 7, RGB(230, 50, 80));
}

void pumpkin(int cx) {
    const uint16_t o = RGB(240, 130, 20), d = RGB(200, 95, 10);
    tft.fillEllipse(cx - 9, FUN_Y + 6, 11, 17, d);
    tft.fillEllipse(cx + 9, FUN_Y + 6, 11, 17, d);
    tft.fillEllipse(cx, FUN_Y + 6, 11, 18, o);
    tft.fillRect(cx - 2, FUN_Y - 18, 5, 8, RGB(80, 120, 40));                   // хвостик
    tft.fillEllipse(cx + 8, FUN_Y - 14, 6, 3, RGB(70, 150, 60));               // листик
}

void coffeeCup(int cx, int step) {
    tft.fillRect(cx - 18, FUN_Y - 40, 37, 30, C_BG);                          // пар — заново
    for (int k = -1; k <= 1; k++) {
        int px = cx + k * 7, py = FUN_Y - 12;
        for (int j = 1; j <= 8; j++) {
            int x = cx + k * 7 + (int)(sinf((j + step) * 0.8f) * 2), y = FUN_Y - 12 - j * 3;
            tft.drawLine(px, py, x, y, C_TEXT2);
            px = x;
            py = y;
        }
    }
    tft.fillEllipse(cx, FUN_Y + 26, 22, 4, RGB(230, 230, 235));                // блюдце
    tft.fillRoundRect(cx - 15, FUN_Y - 8, 30, 32, 8, RGB(245, 245, 250));      // чашка
    tft.drawSmoothCircle(cx + 17, FUN_Y + 6, 6, RGB(245, 245, 250), C_BG);     // ручка
    tft.drawSmoothCircle(cx + 17, FUN_Y + 6, 5, RGB(245, 245, 250), C_BG);
    tft.fillEllipse(cx, FUN_Y - 6, 13, 3, RGB(90, 50, 20));                    // кофе
}

void dedMoroz(int cx) {
    tft.fillSmoothCircle(cx, FUN_Y - 4, 11, SKIN, C_BG);
    tft.fillTriangle(cx - 13, FUN_Y - 10, cx + 13, FUN_Y - 10, cx + 4, FUN_Y - 36, RGB(210, 30, 40));   // шапка
    tft.fillRoundRect(cx - 14, FUN_Y - 13, 28, 6, 3, 0xFFFF);
    tft.fillSmoothCircle(cx + 5, FUN_Y - 36, 4, 0xFFFF, C_BG);
    for (int k = 0; k < 5; k++) tft.fillSmoothCircle(cx - 10 + k * 5, FUN_Y + 10 + (k % 2) * 4, 7, 0xFFFF, C_BG);   // борода
    tft.fillSmoothCircle(cx, FUN_Y + 22, 6, 0xFFFF, C_BG);
    tft.fillEllipse(cx - 4, FUN_Y + 2, 5, 2, 0xFFFF);                          // усы
    tft.fillEllipse(cx + 4, FUN_Y + 2, 5, 2, 0xFFFF);
    tft.fillCircle(cx - 4, FUN_Y - 6, 1, 0);
    tft.fillCircle(cx + 4, FUN_Y - 6, 1, 0);
    tft.fillCircle(cx, FUN_Y - 2, 2, RGB(240, 120, 120));
}

void trophy(int cx, bool shine) {
    const uint16_t g = RGB(250, 200, 40), gd = RGB(200, 150, 20);
    tft.drawSmoothCircle(cx - 14, FUN_Y - 12, 6, g, C_BG);                     // ручки
    tft.drawSmoothCircle(cx + 14, FUN_Y - 12, 6, g, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y - 14, 14, g, C_BG);
    tft.fillRect(cx - 15, FUN_Y - 30, 31, 16, C_BG);                           // срез чаши
    tft.fillRect(cx - 14, FUN_Y - 16, 29, 3, gd);
    tft.fillRect(cx - 3, FUN_Y, 6, 12, g);                                     // ножка
    tft.fillRoundRect(cx - 12, FUN_Y + 12, 24, 7, 2, gd);                      // подставка
    tft.fillRoundRect(cx - 15, FUN_Y + 19, 30, 6, 2, g);
    tft.fillSmoothCircle(cx - 6, FUN_Y - 8, 2, shine ? 0xFFFF : g, g);         // блик
}

void shoppingBag(int cx, int cy, uint16_t c, const char* mark) {
    tft.drawSmoothCircle(cx, cy - 12, 7, RGB(200, 200, 200), C_BG);
    tft.fillRoundRect(cx - 14, cy - 12, 28, 30, 3, c);
    txt(mark, cx, cy - 6, F_S, 0xFFFF, c, TC_DATUM);
}

void ninja(int cx) {
    tft.fillSmoothCircle(cx, FUN_Y, 16, RGB(25, 25, 35), C_BG);
    tft.fillRoundRect(cx - 12, FUN_Y - 6, 24, 9, 3, SKIN);                     // прорезь для глаз
    tft.fillRect(cx - 7, FUN_Y - 4, 4, 3, 0);
    tft.fillRect(cx + 3, FUN_Y - 4, 4, 3, 0);
    tft.fillRect(cx - 16, FUN_Y - 14, 32, 4, RGB(210, 30, 40));                // повязка
    tft.fillTriangle(cx + 14, FUN_Y - 13, cx + 25, FUN_Y - 6, cx + 24, FUN_Y - 16, RGB(210, 30, 40));
    tft.fillTriangle(cx + 14, FUN_Y - 12, cx + 22, FUN_Y + 2, cx + 25, FUN_Y - 2, RGB(210, 30, 40));
}

void mitten(int cx, int cy, bool mirror, uint16_t c) {
    int t = mirror ? 1 : -1;
    tft.fillEllipse(cx + t * 10, cy + 2, 5, 8, c);                             // большой палец
    tft.fillRoundRect(cx - 9, cy - 14, 18, 30, 9, c);
    tft.fillRect(cx - 10, cy + 12, 20, 8, 0xFFFF);                             // манжета
    drawFlake({(int16_t)cx, (int16_t)(cy - 2), 4}, 0xFFFF);
}

void paperFlake(int cx, int s, uint16_t c) {
    for (int k = 0; k < 6; k++) {
        float a = k * PI / 3, ca = cosf(a), sa = sinf(a);
        tft.drawWideLine(cx, FUN_Y, cx + ca * s, FUN_Y + sa * s, 2, c, C_BG);
        for (int j = 1; j <= 2; j++) {                                          // веточки
            float bx = cx + ca * s * j / 3, by = FUN_Y + sa * s * j / 3, b = s / 4.0f;
            tft.drawLine(bx, by, bx + cosf(a + 0.7f) * b, by + sinf(a + 0.7f) * b, c);
            tft.drawLine(bx, by, bx + cosf(a - 0.7f) * b, by + sinf(a - 0.7f) * b, c);
        }
    }
    tft.fillSmoothCircle(cx, FUN_Y, 3, c, C_BG);
}

void funDraw2(Decor d, bool full, bool tick, int step) {
    const int L = DEC_LX, R = DEC_RX;
    switch (d) {
    case DEC_LEFTY:      if (full) { pencil(L); pencil(R); } break;
    case DEC_TELNYASHKA: if (full) { telnyashka(L); telnyashka(R); } break;
    case DEC_LAZY:
    case DEC_SLEEP:      if (tick) { sleepyMoon(L, step); sleepyMoon(R, step + 4); } break;
    case DEC_DOG:        if (tick) { dogFace(L, step % 4 < 2); dogFace(R, step % 4 >= 2); } break;
    case DEC_BEARD:      if (full) { beardFace(L); beardFace(R); } break;
    case DEC_GLASS:      if (full) { facetedGlass(L); facetedGlass(R); } break;
    case DEC_PIRATE:
        if (full) pirateFace(R);
        if (tick) smiley(L, FUN_Y, 18, step % 5 == 0);
        break;
    case DEC_SMILE:      if (tick) { smiley(L, FUN_Y, 18, step % 6 == 0); smiley(R, FUN_Y, 18, step % 6 == 3); } break;
    case DEC_EGG:        if (full) { friedEgg(L); friedEgg(R); } break;
    case DEC_TIE:        if (full) { necktie(L); candy(R); } break;
    case DEC_TEDDY:      if (full) { teddy(L); teddy(R); } break;
    case DEC_PUMPKIN:    if (full) { pumpkin(L); pumpkin(R); } break;
    case DEC_COFFEE:     if (tick) { coffeeCup(L, step); coffeeCup(R, step + 3); } break;
    case DEC_BLACKCAT:
        if (tick) {
            catFace(L, step % 7 == 0, RGB(30, 30, 35), RGB(250, 210, 40));
            catFace(R, step % 9 == 3, RGB(30, 30, 35), RGB(250, 210, 40));
        }
        break;
    case DEC_DEDMOROZ:   if (full) { dedMoroz(L); dedMoroz(R); } break;
    case DEC_RECORD:     if (tick) { trophy(L, step % 4 == 0); trophy(R, step % 4 == 2); } break;
    case DEC_SHOPPING:
        if (full) {
            shoppingBag(L - 6, FUN_Y + 10, RGB(30, 30, 30), "%");
            shoppingBag(L + 10, FUN_Y - 14, RGB(240, 120, 20), "%");
            shoppingBag(R, FUN_Y, RGB(30, 30, 30), "-50");
        }
        break;
    case DEC_NINJA:      if (full) { ninja(L); ninja(R); } break;
    case DEC_MITTEN:
        if (full) {
            mitten(L, FUN_Y, false, RGB(210, 30, 40));
            mitten(R, FUN_Y, true, RGB(210, 30, 40));
        }
        break;
    case DEC_PAPERFLAKE:
        if (tick) {
            uint16_t c = (step % 2) ? 0xFFFF : RGB(190, 220, 255);
            paperFlake(L, 20, c);
            paperFlake(R, 20, (step % 2) ? RGB(190, 220, 255) : 0xFFFF);
        }
        break;
    default: break;
    }
}

void funDraw(Decor d, bool full, bool tick, int step) {
    if (full) garlandWire(RGB(120, 120, 130));
    if (tick) confettiStrip(full);
    const int L = DEC_LX, R = DEC_RX;
    switch (d) {
    case DEC_SNOWMAN:   if (full) { snowman(L); snowman(R); } break;
    case DEC_HUGS:
        if (tick) {
            int r = 12 + (step % 2) * 2;                                         // сердечки «бьются»
            iconClear(L); iconClear(R);
            heart(L, FUN_Y, r, RGB(230, 40, 80));
            heart(R, FUN_Y, r, RGB(255, 120, 170));
        }
        break;
    case DEC_NONET:     if (full) { noInternet(L); noInternet(R); } break;
    case DEC_BRICKS:
        if (full) {
            toyBrick(L - 20, FUN_Y + 14, 40, RGB(220, 40, 40));
            toyBrick(L - 14, FUN_Y - 4, 30, RGB(40, 120, 230));
            toyBrick(L - 10, FUN_Y - 22, 20, RGB(255, 200, 30));
            toyBrick(R - 20, FUN_Y + 14, 40, RGB(60, 180, 70));
            toyBrick(R - 20, FUN_Y - 4, 30, RGB(255, 200, 30));
            toyBrick(R - 4, FUN_Y - 4, 20, RGB(220, 40, 40));
        }
        break;
    case DEC_GROUNDHOG: if (full) { groundhog(L); groundhog(R); } break;
    case DEC_BATTERY:
        if (tick) {
            battery(L, step % 5, RGB(80, 220, 90));
            battery(R, (step + 2) % 5, RGB(80, 220, 90));
        }
        break;
    case DEC_CATS:
        if (tick) {
            catFace(L, step % 7 == 0);
            catFace(R, step % 9 == 3);
        }
        break;
    case DEC_PI:        if (full) { piSign(L, C_ACCENT); piSign(R, C_ACCENT); } break;
    case DEC_LAUGH:
    case DEC_EMOJI:
        if (tick) {
            smiley(L, FUN_Y, 18, d == DEC_EMOJI ? 2 : (step % 4 == 0));
            smiley(R, FUN_Y, 18, d == DEC_EMOJI ? (step % 4 == 2) : (step % 5 == 1));
        }
        break;
    case DEC_STARWARS:
        if (tick) {
            bool b = random(3) != 0;                                             // мечи потрескивают
            lightSaber(L - 12, FUN_Y + 44, L + 14, FUN_Y - 44, RGB(60, 140, 255), b);
            lightSaber(R + 12, FUN_Y + 44, R - 14, FUN_Y - 44, RGB(255, 50, 50), !b);
        }
        break;
    case DEC_TOWEL:     if (full) { towel(L); towel(R); } break;
    case DEC_LADYBUG:
        if (full) {
            ladybug(L, FUN_Y - 8, 14);
            ladybug(R + 4, FUN_Y + 18, 10);
            ladybug(R - 8, FUN_Y - 16, 8);
        }
        break;
    case DEC_SELFIE:
        if (tick) {
            camera(L, step % 6 == 0);
            camera(R, step % 6 == 3);
        }
        break;
    case DEC_UFO:
        if (tick) {
            ufo(L, (int)(sinf(step * 0.5f) * 4), step % 5);
            ufo(R, (int)(sinf(step * 0.5f + 2) * 4), (step + 2) % 5);
        }
        break;
    case DEC_CHOCO:     if (full) { chocolate(L); chocolate(R); } break;
    case DEC_TRAFFIC:
        if (tick) {
            int p = (step / 4) % 3;
            trafficLight(L, p);
            trafficLight(R, 2 - p);
        }
        break;
    default: funDraw2(d, full, tick, step); break;
    }
}

// ---------- отрисовка выбранного праздника ----------
void decorDraw(Decor d, bool full) {
    static unsigned long lastTick = 0;
    static float phase = 0;
    static int step = 0;
    unsigned long period = (d == DEC_XMAS || d == DEC_MAR8) ? 500UL : (d >= DEC_SNOWMAN ? 300UL : 120UL);
    bool tick = millis() - lastTick >= period;
    if (full) lastTick = 0, tick = true;
    if (tick) step++;
    if (d >= DEC_SNOWMAN) {
        funDraw(d, full, tick, step);
        if (tick) lastTick = millis();
        return;
    }

    switch (d) {
    case DEC_XMAS: {
        if (full) {
            garlandWire(RGB(40, 110, 60));
            hangThread(DEC_LX, 46, 36);
            xmasBall(DEC_LX, 96, 11, RGB(220, 40, 60));
            hangThread(DEC_RX, 46, 30);
        }
        if (tick) {
            for (int i = 0; i < XG_BULBS; i++) {
                if (!full && random(3)) continue;
                uint16_t c = NY_COLORS[random(sizeof(NY_COLORS) / sizeof(NY_COLORS[0]))];
                xmasBulb(i, random(4) ? c : lerp565(C_BG, c, 70));
            }
            drawStar(DEC_RX, 94, 14, 6, random(2) ? RGB(255, 200, 60) : RGB(255, 240, 160));
        }
        break;
    }
    case DEC_MAR8: {
        static const uint16_t petals[] = {RGB(255, 120, 170), RGB(255, 60, 90), RGB(255, 255, 255), RGB(255, 170, 210)};
        if (full) {
            garlandWire(RGB(70, 150, 80));
            tulip(DEC_LX, 72, 70, RGB(235, 40, 70));
            tulip(DEC_RX, 72, 70, RGB(255, 140, 190));
            smallFlower(18, 304, RGB(255, 210, 60));                       // мимоза в углах
            smallFlower(30, 298, RGB(255, 210, 60));
            smallFlower(42, 307, RGB(255, 230, 90));
        }
        if (tick)
            for (int i = 0; i < XG_BULBS; i++) {
                if (!full && random(3)) continue;
                int x, y;
                garlandPos(i, x, y);
                smallFlower(x, y, petals[random(4)]);
            }
        break;
    }
    case DEC_MAY1: {
        static const uint16_t flags[] = {RGB(230, 40, 50), RGB(255, 200, 40), RGB(60, 170, 80), RGB(60, 140, 255)};
        if (full) bunting(flags, 4);
        if (tick) {
            phase += 0.35f;
            balloon(DEC_LX, 84 + (int)(sinf(phase) * 3), RGB(230, 40, 50));
            balloon(DEC_RX, 84 + (int)(sinf(phase + 1.7f) * 3), RGB(60, 140, 255));
        }
        break;
    }
    case DEC_MAY9: {
        if (full) {
            stGeorgeRibbon();
            carnation(DEC_RX, 74, 70);
            const uint16_t orange = RGB(240, 140, 20), black = RGB(20, 20, 20);   // бантики-ленточки в углах
            for (int k = 0; k < 5; k++) tft.fillRect(8, 296 + k * 3, 40, 3, (k % 2) ? black : orange);
        }
        if (tick) {                                              // звезда с золотой каймой «дышит»
            phase += 0.25f;
            int g = 160 + (int)(sinf(phase) * 60);
            drawStar(DEC_LX, 92, 17, 7, RGB(255, g, 40));
            drawStar(DEC_LX, 92, 14, 6, RGB(210, 20, 30));
        }
        break;
    }
    case DEC_RUSSIA: {
        static const uint16_t tri[] = {RGB(255, 255, 255), RGB(0, 70, 190), RGB(220, 30, 40)};
        if (full) bunting(tri, 3);
        if (tick) {
            phase += 0.45f;
            wavingFlag(14, 58, tri, 3, phase);
            wavingFlag(DEC_RX - 20, 58, tri, 3, phase + 1.3f);
        }
        break;
    }
    case DEC_UKRAINE: {
        static const uint16_t ua[] = {RGB(0, 90, 190), RGB(255, 213, 0)};
        if (full) bunting(ua, 2);
        if (tick) {
            phase += 0.45f;
            wavingFlag(14, 58, ua, 2, phase);
            wavingFlag(DEC_RX - 20, 58, ua, 2, phase + 1.3f);
        }
        break;
    }
    default: break;
    }
    if (tick) lastTick = millis();
}

SegDigit nyDigs[4];

void nyCountdown(time_t now, long& days, long& secs, int& year, float& progress, bool& celebrate) {
    struct tm t = *localtime(&now);
    year = t.tm_year + 1900 + 1;
    celebrate = (t.tm_mon == 0 && t.tm_mday == 1);
    struct tm a = {}, b = {};
    a.tm_year = t.tm_year;
    a.tm_mday = 1;
    b.tm_year = t.tm_year + 1;
    b.tm_mday = 1;
    a.tm_isdst = b.tm_isdst = -1;
    time_t start = mktime(&a), target = mktime(&b);
    long diff = (long)(target - now);
    days = diff / 86400;
    secs = diff % 86400;
    progress = (float)(now - start) / (float)(target - start);
}

// ---------------------------------------------------------------------
//  Праздничная страница 31 декабря и 1 января: салют, ёлка с подарками, падающий снег.
//  Рисуем прямо на экран без буфера: частица стирается восстановлением градиента неба,
//  а в «занятых» местах (текст, ёлка, подарки, сугроб) не рисуется вовсе — салют и снег
//  как бы проходят за ними.
// ---------------------------------------------------------------------
int festiveMode() {          // 0 — обычный отсчёт, 1 — «31 декабря», 2 — «1 января»
#if HOLIDAY_DEBUG
    if (holidayDbg) return holidayDbg >= DEC_COUNT ? holidayDbg - DEC_COUNT + 1 : 0;
#endif
#if NY_FESTIVE_TEST
    return NY_FESTIVE_TEST;
#else
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    if (t.tm_mon == 11 && t.tm_mday == 31) return 1;
    if (t.tm_mon == 0 && t.tm_mday == 1) return 2;
    return 0;
#endif
}

constexpr int FS_TEXT_Y = 140;                  // текст и цифры — левая нижняя часть
constexpr int FS_TEXT_X1 = 300;
constexpr int GIFT_Y = 290;                     // низ подарков (на сугробе)

struct Gift { int16_t x, w, h; uint16_t box, ribbon; };
const Gift GIFTS[] = {
    {318, 34, 28, RGB(220, 40, 60), RGB(255, 210, 80)},
    {356, 24, 20, RGB(60, 140, 255), RGB(255, 255, 255)},
    {414, 30, 34, RGB(150, 70, 220), RGB(120, 255, 160)},
    {450, 22, 18, RGB(255, 170, 40), RGB(220, 40, 60)},
};

// Можно ли рисовать частицу в этой точке (не текст, не ёлка, не подарки, не сугроб)
bool festiveFree(int x, int y) {
    if (x < 0 || x >= W || y < 0 || y >= H) return false;
    if (x < FS_TEXT_X1 && y >= FS_TEXT_Y) return false;                 // текст и отсчёт
    if (y >= 300) return false;                                         // точки навигации
    if (x >= MENU_BTN_X - 4 && x <= MENU_BTN_X + MENU_BTN_W + 4 && y >= MENU_BTN_Y - 4) return false;   // кнопка меню
    // ёлка: три яруса-треугольника и звезда
    struct Tier { int apex, base, hw; } tiers[] = {{46, 112, 42}, {80, 176, 62}, {126, 244, 84}};
    for (auto& t : tiers)
        if (y >= t.apex && y <= t.base && abs(x - NY_TREE_X) <= t.hw * (y - t.apex) / (t.base - t.apex) + 2) return false;
    if (abs(x - NY_TREE_X) <= 18 && y >= 18 && y <= 54) return false;  // звезда
    if (abs(x - NY_TREE_X) <= 12 && y >= 236) return false;            // ствол
    long dx = x - NY_TREE_X, dy = y - 288;                              // сугроб
    if (dx * dx * 18 * 18 + dy * dy * 98 * 98 <= 98L * 98 * 18 * 18) return false;
    for (const auto& g : GIFTS)
        if (x >= g.x - 4 && x <= g.x + g.w + 4 && y >= GIFT_Y - g.h - 10 && y <= GIFT_Y) return false;
    return true;
}

void drawGift(const Gift& g) {
    int y = GIFT_Y - g.h;
    tft.fillRoundRect(g.x, y, g.w, g.h, 3, g.box);
    tft.fillRect(g.x + g.w / 2 - 2, y, 4, g.h, g.ribbon);              // лента вертикально
    tft.fillRect(g.x, y + g.h / 2 - 2, g.w, 4, g.ribbon);              // и горизонтально
    tft.fillTriangle(g.x + g.w / 2, y, g.x + g.w / 2 - 8, y - 7, g.x + g.w / 2 - 6, y + 1, g.ribbon);   // бант
    tft.fillTriangle(g.x + g.w / 2, y, g.x + g.w / 2 + 8, y - 7, g.x + g.w / 2 + 6, y + 1, g.ribbon);
    tft.fillCircle(g.x + g.w / 2, y, 2, g.ribbon);
}

// ---------- салют ----------
constexpr int FW_SPARKS = 96, FW_ROCKETS = 3;
struct Spark { float x, y, vx, vy; int16_t px, py; uint8_t life, max, sz; uint16_t col; bool on; };
struct Rocket { float x, y, vy; int16_t px, py; int16_t burstY; uint16_t col; bool on; };
Spark sparks[FW_SPARKS];
Rocket rockets[FW_ROCKETS];
const uint16_t FW_COLORS[] = {RGB(255, 80, 80), RGB(255, 210, 70), RGB(90, 200, 255), RGB(255, 120, 230),
                              RGB(130, 255, 150), RGB(255, 255, 255), RGB(255, 150, 60)};

// ---------- снег ----------
constexpr int SNOW_N = 46;
struct Snow { float x, y, vy, drift; int16_t px, py; uint8_t s; };
Snow snow[SNOW_N];

void dotErase(int x, int y, int s) {
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++)
            if (festiveFree(xx, yy)) tft.drawPixel(xx, yy, nyBg(yy));
}

void dotDraw(int x, int y, int s, uint16_t c) {
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++)
            if (festiveFree(xx, yy)) tft.drawPixel(xx, yy, c);
}

void launchRocket(Rocket& r) {
    r.x = random(40, 280);
    r.y = FS_TEXT_Y - 4;
    r.vy = -(2.6f + random(0, 100) / 100.0f);
    r.burstY = random(36, 96);
    r.col = FW_COLORS[random(sizeof(FW_COLORS) / sizeof(FW_COLORS[0]))];
    r.px = r.py = -1;
    r.on = true;
}

void burst(const Rocket& r) {
    int n = 0;
    uint16_t col2 = FW_COLORS[random(sizeof(FW_COLORS) / sizeof(FW_COLORS[0]))];   // второй цвет — пёстрый салют
    for (auto& s : sparks) {
        if (s.on) continue;
        float a = random(0, 628) / 100.0f, v = 1.3f + random(0, 190) / 100.0f;
        s.x = r.x;
        s.y = r.y;
        s.vx = cosf(a) * v;
        s.vy = sinf(a) * v;
        s.max = s.life = 30 + random(0, 18);
        s.col = (n % 3) ? r.col : col2;
        s.px = s.py = -1;
        s.on = true;
        if (++n >= 32) break;
    }
}

void festiveInitParticles() {
    for (auto& s : sparks) s.on = false;
    for (auto& r : rockets) r.on = false;
    for (auto& f : snow) {
        f.x = random(0, W);
        f.y = random(0, H);
        f.vy = 0.4f + random(0, 70) / 100.0f;
        f.drift = random(-30, 31) / 100.0f;
        f.s = random(0, 3) ? 2 : 3;
        f.px = f.py = -1;
    }
}

void festiveFrame() {
    static unsigned long nextRocket = 0;
    // ракеты: взлетают со следом и взрываются на своей высоте
    if (millis() >= nextRocket) {
        for (auto& r : rockets)
            if (!r.on) {
                launchRocket(r);
                break;
            }
        nextRocket = millis() + random(400, 1100);
    }
    for (auto& r : rockets) {
        if (!r.on) continue;
        if (r.px >= 0) dotErase(r.px, r.py, 2);
        r.y += r.vy;
        if (r.y <= r.burstY) {
            r.on = false;
            burst(r);
            continue;
        }
        r.px = (int)r.x;
        r.py = (int)r.y;
        dotDraw(r.px, r.py, 2, RGB(255, 230, 180));
    }
    // искры: летят, тормозят, падают и гаснут к цвету неба
    for (auto& s : sparks) {
        if (!s.on) continue;
        if (s.px >= 0) dotErase(s.px, s.py, s.sz);
        if (!s.life--) {
            s.on = false;
            continue;
        }
        s.vx *= 0.97f;
        s.vy = s.vy * 0.97f + 0.05f;
        s.x += s.vx;
        s.y += s.vy;
        s.px = (int)s.x;
        s.py = (int)s.y;
        int k = s.life * 256 / s.max;
        s.sz = k > 150 ? 3 : 2;                      // свежие искры крупнее
        uint16_t c = lerp565(nyBg(s.py), (k > 200 && random(3) == 0) ? 0xFFFF : s.col, k);   // искорки мерцают
        dotDraw(s.px, s.py, s.sz, c);
    }
    // снег: падает с покачиванием, за текстом и ёлкой «прячется»
    for (auto& f : snow) {
        if (f.px >= 0) dotErase(f.px, f.py, f.s);
        f.y += f.vy;
        f.x += f.drift + sinf((f.y + f.x) * 0.05f) * 0.3f;
        if (f.y >= H || f.x < 0 || f.x >= W) {
            f.y = 0;
            f.x = random(0, W);
        }
        f.px = (int)f.x;
        f.py = (int)f.y;
        dotDraw(f.px, f.py, f.s, NY_SNOW);
    }
}

SegDigit fsDigs[6];

void festiveDigits(const char* s, int x, int y, int w, int h, int t, int gap, bool full) {
    int n = strlen(s);
    uint16_t off = lerp565(nyBg(y + h / 2), NY_GOLD, 36);
    for (int i = 0, d = 0; i < n && d < 6; i++) {
        if (s[i] == ':') {
            if (full) {
                tft.fillRect(x, y + h * 3 / 10 - t / 2, t, t, NY_GOLD);
                tft.fillRect(x, y + h * 7 / 10 - t / 2, t, t, NY_GOLD);
            }
            x += t + gap;
            continue;
        }
        SegDigit& g = fsDigs[d++];
        uint8_t m = SEG_MASK[s[i] - '0'];
        if (full) {
            g.x = x;
            g.y = y;
            g.w = w;
            g.h = h;
            g.t = t;
            g.stagger = 25;
            g.dur = 110;
            g.on = NY_GOLD;
            g.off = off;
            segDrawAll(g, m);
        } else {
            segSet(g, m);
        }
        segUpdate(g);
        x += w + gap;
    }
}

void drawFestive(bool full) {
    static unsigned long lastFrame = 0, lastTwinkle = 0;
    static int shownMode = -1;
    int mode = festiveMode();
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    int year = t.tm_year + 1900 + (mode == 1 ? 1 : 0);
#if NY_FESTIVE_TEST == 2
    year = t.tm_year + 1900 + 1;                // в тесте «1 января» — показать наступающий год
#endif

    if (full || mode != shownMode) {
        shownMode = mode;
        nyRect(0, 0, W, H);
        drawTree();
        for (const auto& g : GIFTS) drawGift(g);
        drawBottomBar();
        festiveInitParticles();
#if HOLIDAY_DEBUG
        drawDebugButton();
        {
            char dl[48];
            snprintf(dl, sizeof(dl), "%d/%d: %s", holidayDbg, HDBG_COUNT - 1, decorName(holidayDbg));
            nyText(dl, DBG_BTN_X + DBG_BTN_W + 8, 286, F_S, NY_TEXT2);
        }
#endif
        if (mode == 1) {
            nyText("Сегодня", 16, FS_TEXT_Y + 4, F_M, NY_TEXT2);
            nyText("Новый год!", 16, FS_TEXT_Y + 30, F_T, NY_GOLD);
        } else {
            nyText("С Новым годом!", 16, FS_TEXT_Y + 4, F_T, NY_GOLD);
            nyText("Счастья, тепла и удачи!", 16, 262, F_S, NY_TEXT);
        }
        lastFrame = 0;
    }

    // отсчёт до полуночи (31-го) или номер года (1-го) — золотыми сегментами
    if (mode == 1) {
        long left = 86400L - (t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec);
        if (left >= 86400L) left = 0;
        char hms[12];
        snprintf(hms, sizeof(hms), "%02ld:%02ld:%02ld", left / 3600, (left / 60) % 60, left % 60);
        festiveDigits(hms, 16, 214, 30, 56, 7, 6, full || lastFrame == 0);
    } else {
        char y[8];
        snprintf(y, sizeof(y), "%d", year);
        festiveDigits(y, 16, 184, 44, 70, 9, 12, full || lastFrame == 0);
    }

    // анимация салюта и снега ~33 кадра в секунду
    if (millis() - lastFrame >= 30) {
        lastFrame = millis();
        festiveFrame();
    }
    // гирлянда на ёлке и звезда
    if (full || millis() - lastTwinkle > 450) {
        lastTwinkle = millis();
        for (const auto& o : NY_ORN) {
            if (!full && random(3)) continue;
            tft.fillCircle(o.x, o.y, o.r, NY_COLORS[random(sizeof(NY_COLORS) / sizeof(NY_COLORS[0]))]);
        }
        drawStar(NY_TREE_X, 36, 15, 6, random(2) ? NY_GOLD : RGB(255, 240, 160));
    }
}

// На праздники «домашний» экран — праздничная страница
Screen homeScreen() {
#if NY_FESTIVE_AUTO
    if (festiveMode()) return S_NEWYEAR;
#endif
    return S_CLOCK;
}

void drawNewYear(bool full) {
    if (festiveMode()) return drawFestive(full);
    static unsigned long lastSec = 0, lastTwinkle = 0;
    static long shownDays = -1;
    static bool shownCelebrate = false;

    time_t now = time(nullptr);
    long days, secs;
    int year;
    float progress;
    bool celebrate;
    nyCountdown(now, days, secs, year, progress, celebrate);

    char num[8];
    if (celebrate) snprintf(num, sizeof(num), "%d", year - 1);
    else snprintf(num, sizeof(num), "%ld", days);
    int nd = strlen(num);

    // полностью перерисовываем при входе и раз в сутки (новое число дней, подпись, прогресс года)
    if (full || celebrate != shownCelebrate || days != shownDays) {
        shownCelebrate = celebrate;
        nyRect(0, 0, W, H);
        drawTree();
        for (const auto& f : NY_FLAKES) drawFlake(f, NY_SNOW);
        drawBottomBar();

        nyText(celebrate ? "С Новым годом!" : "До Нового года", 24, 12, F_T, celebrate ? NY_GOLD : NY_TEXT);
        uint16_t off = lerp565(nyBg(100), NY_GOLD, 40);
        for (int i = 0; i < nd; i++) {
            SegDigit& d = nyDigs[i];
            d.x = 24 + i * 68;
            d.y = 54;
            d.w = DIG_W;
            d.h = DIG_H;
            d.t = DIG_T;
            d.stagger = 35;
            d.dur = 140;
            d.on = NY_GOLD;
            d.off = off;
            segDrawAll(d, SEG_MASK[num[i] - '0']);
        }
        if (celebrate) {
            nyText("Счастья, тепла и удачи!", 24, 172, F_M, NY_TEXT);
        } else {
            nyText(plural(days, "день", "дня", "дней"), 24 + nd * 68, 54 + DIG_H - 33, F_M, NY_GOLD);
            nyText("и ещё", 24, 166, F_S, RGB(200, 200, 230));
        }
        // прогресс года
        char pr[48];
        snprintf(pr, sizeof(pr), "%d год прошёл на %d%%", year - 1, (int)(progress * 100));
        nyText(celebrate ? "Новый год наступил!" : pr, 24, 236, F_S, RGB(200, 200, 230));
        const int bw = 260;
        tft.fillRoundRect(24, 262, bw, 12, 6, lerp565(nyBg(268), NY_TEXT, 50));
        int fw = max(12, (int)(bw * (celebrate ? 1.0f : progress)));
        for (int x = 0; x < fw; x++) {   // полоса: золото -> красный
            uint16_t c = lerp565(NY_GOLD, RGB(255, 70, 90), x * 256 / bw);
            tft.drawFastVLine(24 + x, 263, 10, c);
        }
        tft.drawRoundRect(24, 262, bw, 12, 6, nyBg(268));   // скруглить края
        shownDays = days;
        lastSec = 0;
    }

    // Обратный отсчёт часов, минут и секунд
    if (!celebrate && millis() - lastSec >= 250) {
        static long shownSecs = -1;
        if (secs != shownSecs || lastSec == 0) {
            shownSecs = secs;
            char hms[16];
            snprintf(hms, sizeof(hms), "%02ld:%02ld:%02ld", secs / 3600, (secs / 60) % 60, secs % 60);
            nyRect(20, 186, 220, 40);
            nyText(hms, 24, 186, F_T, NY_TEXT);
        }
        lastSec = millis();
    }


    // Мерцание игрушек и снежинок
    if (full || millis() - lastTwinkle > 450) {
        lastTwinkle = millis();
        for (const auto& o : NY_ORN) {
            if (!full && random(3)) continue;
            uint16_t c = NY_COLORS[random(sizeof(NY_COLORS) / sizeof(NY_COLORS[0]))];
            tft.fillCircle(o.x, o.y, o.r, c);
        }
        for (const auto& f : NY_FLAKES) {
            if (random(4)) continue;
            drawFlake(f, random(2) ? NY_SNOW : lerp565(nyBg(f.y), NY_SNOW, 110));
        }
        // звезда переливается
        drawStar(NY_TREE_X, 36, 15, 6, random(2) ? NY_GOLD : RGB(255, 240, 160));
    }
}

// =====================================================================
//  Показания для графиков: раз в минуту отправляем на сервер
// =====================================================================
void postSensors() {
    if (WiFi.status() != WL_CONNECTED) return;
    char body[96], part[32];
    body[0] = '\0';
    if (indoorFresh()) {
        snprintf(part, sizeof(part), "\"t\":%.2f,\"h\":%.1f", indoor.t, indoor.h);
        strlcat(body, part, sizeof(body));
    }
    if (baro.present && baro.ok) {
        snprintf(part, sizeof(part), "%s\"p\":%.2f", body[0] ? "," : "", baro.hpa);
        strlcat(body, part, sizeof(body));
    }
    if (!body[0]) return;
    char json[112];
    snprintf(json, sizeof(json), "{%s}", body);

    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/sensors")) return;
    http.setUserAgent("DIYClock/" FW_FULL);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(json);
    http.end();
    if (code != HTTP_CODE_OK) Serial.printf("sensors POST: %d\n", code);
}

// =====================================================================
//  Экран "За сутки": графики температуры и давления
// =====================================================================
constexpr int HIST_POINTS = 144;               // по 10 минут за 24 часа
constexpr int16_t NO_VAL = INT16_MIN;

struct History {
    int16_t t[HIST_POINTS], p[HIST_POINTS];    // значение * 10
    uint32_t end = 0, step = 600;              // правая граница (unix) и шаг точки, с
    bool ok = false;
    unsigned long fetchedAt = 0;
    char err[40] = "";
} hist24;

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

// Одна карточка с графиком
struct ChartStyle {
    const char* title;
    const char* sub;
    const char* unit;      // после значения: "°" или " мм"
    uint16_t color;
    int minSpan;           // минимальный размах шкалы, в десятых
    int roundTo;           // шкала округляется до (в десятых)
};

void drawChartCard(int cx, int cy, int cw, int ch, const ChartStyle& st, const int16_t* v, const char* liveVal) {
    panel(cx, cy, cw, ch);
    txt(st.title, cx + 14, cy + 8, F_S, C_TEXT, C_CARD);
    useFont(F_S);
    txt(st.sub, cx + 14 + tft.textWidth(st.title) + 8, cy + 8, F_S, C_TEXT2, C_CARD);

    const int x0 = cx + 14, x1 = cx + cw - 50, y0 = cy + 46, y1 = cy + ch - 26;

    // Пределы шкалы
    int lo = INT16_MAX, hi = INT16_MIN, last = NO_VAL, n = 0;
    for (int i = 0; i < HIST_POINTS; i++) {
        if (v[i] == NO_VAL) continue;
        lo = min(lo, (int)v[i]);
        hi = max(hi, (int)v[i]);
        last = v[i];
        n++;
    }

    // Текущее значение — крупно справа вверху
    char cur[24] = "—", num[16];
    if (liveVal) strlcpy(cur, liveVal, sizeof(cur));
    else if (last != NO_VAL) {
        fmtNum(num, sizeof(num), last / 10.0, st.minSpan >= 40 ? 0 : 1);
        snprintf(cur, sizeof(cur), "%s%s", num, st.unit);
    }
    txt(cur, cx + cw - 14, cy + 4, F_M, st.color, C_CARD, TR_DATUM, 0, false);
    useFont(F_M);
    const int curW = tft.textWidth(cur);

    if (n < 2) {
        txt(hist24.err[0] ? hist24.err : "данные копятся — график появится через пару минут",
            (x0 + x1) / 2, (y0 + y1) / 2 - 10, F_S, C_DIM, C_CARD, TC_DATUM, 0, false);
        return;
    }

    int span = max(hi - lo, st.minSpan);
    int mid = (hi + lo) / 2;
    lo = mid - span / 2 - span / 8;
    hi = mid + span / 2 + span / 8;
    lo = (int)floorf(lo / (float)st.roundTo) * st.roundTo;
    hi = (int)ceilf(hi / (float)st.roundTo) * st.roundTo;
    auto Y = [&](int val) { return y1 - (int)((long)(val - lo) * (y1 - y0) / max(1, hi - lo)); };

    // Сетка: три горизонтали пунктиром и подписи шкалы справа
    for (int k = 0; k <= 2; k++) {
        int gy = y0 + (y1 - y0) * k / 2;
        for (int x = x0; x < x1; x += 6) tft.drawFastHLine(x, gy, 3, C_LINE);
        int gv = hi - (hi - lo) * k / 2;
        fmtNum(num, sizeof(num), gv / 10.0, st.roundTo >= 10 ? 0 : 1);
        txt(num, cx + cw - 10, gy - 11, F_S, C_TEXT2, C_CARD, TR_DATUM, 0, false);
    }

    // Вертикали каждые 6 часов и подписи времени
    const long spanSec = (long)hist24.step * HIST_POINTS;
    const long start = (long)hist24.end - spanSec;
    for (long t = (start / 3600 + 1) * 3600; t < (long)hist24.end; t += 3600) {
        time_t tt = t;
        struct tm* lt = localtime(&tt);
        if (lt->tm_hour % 6) continue;
        int gx = x0 + (int)((t - start) * (x1 - x0) / spanSec);
        for (int y = y0; y < y1; y += 6) tft.drawFastVLine(gx, y, 3, C_LINE);
        char hl[8];
        snprintf(hl, sizeof(hl), "%02d:00", lt->tm_hour);
        txt(hl, gx, y1 + 4, F_S, C_TEXT2, C_CARD, TC_DATUM, 0, false);
    }

    // Полупрозрачная заливка: от линии вниз, прозрачность растёт к низу. Рисуем полосами
    // по 4 px, у каждой полосы свой цвет — это быстрее, чем по пикселю.
    const int BAND = 4;
    auto X = [&](int i) { return x0 + i * (x1 - x0) / (HIST_POINTS - 1); };
    for (int i = 0; i < HIST_POINTS - 1; i++) {
        if (v[i] == NO_VAL || v[i + 1] == NO_VAL) continue;
        int xa = X(i), xb = X(i + 1);
        for (int x = xa; x < xb || (i == HIST_POINTS - 2 && x == xb); x++) {
            int yv = Y(v[i] + (v[i + 1] - v[i]) * (x - xa) / max(1, xb - xa));
            for (int y = yv; y < y1; ) {
                int band = (y - y0) / BAND;
                int yEnd = min(y1, y0 + (band + 1) * BAND);
                int a = 120 - (y - y0) * 100 / max(1, y1 - y0);   // 120 вверху -> 20 внизу (из 256)
                tft.drawFastVLine(x, y, yEnd - y, lerp565(C_CARD, st.color, a));
                y = yEnd;
            }
        }
    }

    // Линия: мягкое свечение + яркая середина в 2 px
    uint16_t glow = lerp565(C_CARD, st.color, 110);
    for (int i = 0; i < HIST_POINTS - 1; i++) {
        if (v[i] == NO_VAL || v[i + 1] == NO_VAL) continue;
        int xa = X(i), xb = X(i + 1), ya = Y(v[i]), yb = Y(v[i + 1]);
        tft.drawLine(xa, ya - 2, xb, yb - 2, glow);
        tft.drawLine(xa, ya + 1, xb, yb + 1, glow);
        tft.drawLine(xa, ya, xb, yb, st.color);
        tft.drawLine(xa, ya - 1, xb, yb - 1, st.color);
    }
    // Последняя точка — кружок
    for (int i = HIST_POINTS - 1; i >= 0; i--) {
        if (v[i] == NO_VAL) continue;
        tft.fillSmoothCircle(X(i), Y(v[i]), 4, st.color, C_CARD);
        tft.fillSmoothCircle(X(i), Y(v[i]), 2, C_CARD, st.color);
        break;
    }

    // Мин и макс за сутки — под заголовком
    int mn = INT16_MAX, mx = INT16_MIN;
    for (int i = 0; i < HIST_POINTS; i++)
        if (v[i] != NO_VAL) { mn = min(mn, (int)v[i]); mx = max(mx, (int)v[i]); }
    char a[16], b[16], mm[48];
    int dec = st.minSpan >= 40 ? 0 : 1;
    fmtNum(a, sizeof(a), mn / 10.0, dec);
    fmtNum(b, sizeof(b), mx / 10.0, dec);
    snprintf(mm, sizeof(mm), "мин %s · макс %s", a, b);
    txt(mm, cx + cw - 14 - curW - 14, cy + 9, F_S, C_DIM, C_CARD, TR_DATUM, 0, false);
}

void drawGraph(bool full) {
    static unsigned long lastDraw = 0;
    static uint32_t shownHash = 0;
    bool due = hist24.ok && millis() - hist24.fetchedAt > HISTORY_REFRESH_MS;
    if (!full && !due) return;
    if (full || due) fetchHistory();
    lastDraw = millis();
    (void)lastDraw;

    // Плановое обновление: если данные и текущие показания те же — экран не трогаем,
    // если изменились — перерисовываются только карточки, без стирания всего экрана
    uint32_t h = hashMix(hist24.end, hist24.ok);
    for (int i = 0; i < HIST_POINTS; i++) h = hashMix(hashMix(h, (uint16_t)hist24.t[i]), (uint16_t)hist24.p[i]);
    h = hashMix(h, indoorFresh() ? (int32_t)lroundf(indoor.t * 10) : -9999);
    h = hashMix(h, baro.present && baro.ok ? (int32_t)lroundf(baro.hpa * 0.750062f) : -9999);
    if (!full && h == shownHash) return;
    shownHash = h;

    if (full) {
        drawChrome();
        drawScreenHeader("За сутки", "каждые 10 минут");
    }

    char live[24], num[16];
    const ChartStyle temp = {"Температура", "дома", "°", C_OBS, 20, 10};
    const ChartStyle pres = {"Давление", "мм рт. ст.", "", C_ACCENT, 40, 10};
    // Текущие значения — прямо с датчиков, если они живы
    const char* tLive = nullptr;
    if (indoorFresh()) {
        fmtNum(num, sizeof(num), indoor.t, 1);
        snprintf(live, sizeof(live), "%s°", num);
        tLive = live;
    }
    drawChartCard(12, 46, W - 24, 128, temp, hist24.t, tLive);

    char liveP[24];
    const char* pLive = nullptr;
    if (baro.present && baro.ok) {
        fmtNum(num, sizeof(num), baro.hpa * 0.750062f, 0);
        snprintf(liveP, sizeof(liveP), "%s", num);
        pLive = liveP;
    }
    drawChartCard(12, 178, W - 24, 128, pres, hist24.p, pLive);
    drawBottomBar();
}

// =====================================================================
//  Диспетчер экранов
// =====================================================================
// =====================================================================
//  Солнечная система: где планеты сегодня. Орбиты — не в масштабе, а наглядно:
//  ровные наклонные эллипсы. Углы — настоящие (средние долготы планет), вид с севера,
//  против часовой стрелки; направление на точку весеннего равноденствия — вправо.
//  При открытии — «перемотка» на 120 дней вперёд до сегодняшнего дня, дальше Луна
//  кружит вокруг Земли, Солнце мерцает, звёзды перемигиваются.
// =====================================================================
const uint16_t SPACE = RGB(3, 5, 18);   // тёмно-синий «космос»

struct PlanetDef {
    const char* name;
    float l0, n;              // средняя долгота на J2000, градусы; скорость, градусы в сутки
    uint8_t rx;               // полуось орбиты на экране (по горизонтали)
    uint8_t r;                // радиус кружка
    uint16_t c;
};
const PlanetDef PLANETS[] = {
    {"Меркурий", 252.25f, 4.09233f, 48, 3, RGB(180, 170, 160)},
    {"Венера",   181.98f, 1.60213f, 69, 5, RGB(240, 200, 120)},
    {"Земля",    100.46f, 0.98561f, 91, 5, RGB(70, 150, 255)},
    {"Марс",     355.45f, 0.52403f, 114, 4, RGB(230, 90, 50)},
    {"Юпитер",    34.40f, 0.08309f, 140, 10, RGB(220, 170, 120)},
    {"Сатурн",    49.94f, 0.03346f, 168, 8, RGB(230, 205, 140)},
    {"Уран",     313.23f, 0.01173f, 194, 6, RGB(140, 220, 230)},
    {"Нептун",   304.88f, 0.00598f, 218, 6, RGB(80, 110, 240)},
};
constexpr int PLN = sizeof(PLANETS) / sizeof(PLANETS[0]);
constexpr int SS_CX = 240, SS_CY = 176;
constexpr float SS_TILT = 0.48f;              // сплющенность эллипсов — «взгляд сбоку сверху»
constexpr int SS_SUN_R = 12;
constexpr int SS_STARS = 70;
constexpr unsigned long SS_INTRO_MS = 2800;
constexpr float SS_INTRO_DAYS = 120;

struct SolarState {
    int16_t px[PLN], py[PLN];                  // где нарисованы планеты
    bool drawn = false;
    int16_t sx[SS_STARS], sy[SS_STARS];
    uint8_t sb[SS_STARS];                     // яркость звезды
    unsigned long t0 = 0, lastFrame = 0, lastTwinkle = 0, lastSun = 0;
    bool intro = false;
    float moonA = 0;
    int16_t mx = -100, my = -100;
    uint8_t sunPhase = 0;
} ss;

int ssRy(int rx) { return (int)(rx * SS_TILT + 0.5f); }

float planetLon(int i, float days) {           // градусы
    float l = PLANETS[i].l0 + PLANETS[i].n * days;
    l = fmodf(l, 360.0f);
    return l < 0 ? l + 360 : l;
}

void planetXY(int i, float days, int& x, int& y) {
    float a = planetLon(i, days) * DEG_TO_RAD;
    x = SS_CX + (int)lroundf(PLANETS[i].rx * cosf(a));
    y = SS_CY - (int)lroundf(ssRy(PLANETS[i].rx) * sinf(a));
}

float daysJ2000() { return (time(nullptr) - 946728000L) / 86400.0f; }

uint16_t starColor(uint8_t b) { return RGB(b, b, min(255, b + 30)); }

void drawOrbit(int i) {
    tft.drawEllipse(SS_CX, SS_CY, PLANETS[i].rx, ssRy(PLANETS[i].rx), i == 2 ? RGB(36, 102, 122) : RGB(35, 44, 69));
}

// Солнце: ядро рисуется один раз, «дыхание» короны — только перекраска колец вокруг него.
// Каждое кольцо закрашивает лишь свои пиксели, поэтому ничего не мигает.
void drawSunCore() {
    tft.fillSmoothCircle(SS_CX, SS_CY, SS_SUN_R, RGB(255, 200, 60), SPACE);
    tft.fillSmoothCircle(SS_CX - 3, SS_CY - 3, 5, RGB(255, 235, 150), RGB(255, 200, 60));
}

void drawCorona() {
    static const uint8_t PULSE[] = {0, 12, 24, 36, 44, 36, 24, 12};
    int p = PULSE[ss.sunPhase % 8];
    for (int k = 1; k <= 3; k++) {                       // до радиуса 19 — Меркурий не задевает
        int r = SS_SUN_R + 2 * k + 1;
        uint16_t c = lerp565(SPACE, RGB(255, 150, 30), (60 + p) * (4 - k) / 3);
        tft.drawSmoothArc(SS_CX, SS_CY, r, r - 2, 0, 360, c, SPACE, false);
    }
}

void drawSun() {
    drawCorona();
    drawSunCore();
}

void drawPlanet(int i, int x, int y) {
    const PlanetDef& p = PLANETS[i];
    if (i == 5) tft.drawEllipse(x, y, p.r + 6, 3, RGB(200, 180, 120));          // кольца Сатурна
    tft.fillSmoothCircle(x, y, p.r, p.c, SPACE);
    tft.fillSmoothCircle(x - p.r / 3, y - p.r / 3, max(1, int(p.r / 3)), lerp565(p.c, 0xFFFF, 98), p.c);
    if (i == 4) {                                                                 // полосы Юпитера
        tft.drawFastHLine(x - 8, y - 3, 17, RGB(180, 120, 80));
        tft.drawFastHLine(x - 9, y + 2, 19, RGB(190, 130, 90));
        tft.fillCircle(x + 3, y + 4, 2, RGB(200, 90, 60));                        // Большое красное пятно
    }
    if (i == 2) tft.drawPixel(x - 1, y - 2, RGB(120, 220, 120));                  // материк :)
    if (i == 5) tft.drawFastHLine(x - p.r - 6, y, 2 * p.r + 13, RGB(200, 180, 120));
}

// Стереть место, где было тело, и восстановить под ним сцену — строго внутри этого
// квадрата (viewport обрезает рисование), так что соседние планеты и орбиты не мигают
void ssRestore(int x, int y, int r, int skip = -1) {
    const int x0 = x - r - 1, y0 = y - r - 1, n = 2 * r + 3;
    tft.setViewport(x0, y0, n, n, false);
    tft.fillRect(x0, y0, n, n, SPACE);
    for (int i = 0; i < SS_STARS; i++)
        if (ss.sx[i] >= x0 && ss.sx[i] < x0 + n && ss.sy[i] >= y0 && ss.sy[i] < y0 + n)
            tft.drawPixel(ss.sx[i], ss.sy[i], starColor(ss.sb[i]));
    for (int i = 0; i < PLN; i++) drawOrbit(i);
    if (abs(x - SS_CX) < r + 24 && abs(y - SS_CY) < r + 24) drawSun();
    for (int i = 0; i < PLN; i++)
        if (i != skip) drawPlanet(i, ss.px[i], ss.py[i]);
    tft.resetViewport();
}

// Луна ходит по своей орбите вокруг Земли и не касается её — стирать приходится только
// саму Луну, Земля не перерисовывается и не мигает
constexpr int MOON_RX = 12, MOON_RY = 9;

void drawMoon() {
    if (!ss.drawn) return;
    const int ex = ss.px[2], ey = ss.py[2];
    int x = ex + (int)lroundf(MOON_RX * cosf(ss.moonA)), y = ey - (int)lroundf(MOON_RY * sinf(ss.moonA));
    if (x == ss.mx && y == ss.my) return;
    if (ss.mx > -100) ssRestore(ss.mx, ss.my, 2);
    tft.fillSmoothCircle(x, y, 2, RGB(215, 215, 215), SPACE);
    ss.mx = x;
    ss.my = y;
}

void drawSolarStatic() {
    tft.fillScreen(SPACE);
    for (int i = 0; i < SS_STARS; i++) tft.drawPixel(ss.sx[i], ss.sy[i], starColor(ss.sb[i]));
    txt("Солнечная система", 20, 8, F_T, RGB(235, 240, 255), SPACE);
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    char d[40];
    snprintf(d, sizeof(d), "%d %s %d", t->tm_mday, monthsGen[t->tm_mon], t->tm_year + 1900);
    txt(d, W - 20, 18, F_S, RGB(150, 160, 190), SPACE, TR_DATUM);
    drawBottomBar();
}

bool ssBoxFree(int x0, int y0, int w, int h) {             // прямоугольник подписи никого не задевает
    if (x0 < 16 || x0 + w > W - 16 || y0 < 46 || y0 + h > 280) return false;
    if (x0 < SS_CX + 22 && x0 + w > SS_CX - 22 && y0 < SS_CY + 22 && y0 + h > SS_CY - 22) return false;
    for (int i = 0; i < PLN; i++) {
        int r = PLANETS[i].r + (i == 5 ? 7 : 2);
        if (x0 < ss.px[i] + r && x0 + w > ss.px[i] - r && y0 < ss.py[i] + r && y0 + h > ss.py[i] - r) return false;
    }
    return true;
}

void drawSolarLabels() {
    // подписи — только после перемотки; у Земли — «мы здесь», место выбираем свободное
    const char* lab = "мы здесь";
    useFont(F_S);
    const int w = tft.textWidth(lab), h = 23, ex = ss.px[2], ey = ss.py[2];
    const int cand[][2] = {{ex + 12, ey - 36}, {ex - 12 - w, ey - 36}, {ex + 12, ey + 14},
                           {ex - 12 - w, ey + 14}, {ex - w / 2, ey - 40}, {ex - w / 2, ey + 16}};
    int k = 0;
    for (int i = 0; i < 6; i++)
        if (ssBoxFree(cand[i][0], cand[i][1], w, h)) { k = i; break; }
    txt(lab, cand[k][0], cand[k][1], F_S, RGB(120, 180, 255), SPACE, TL_DATUM, 0, false);
    txt("не в масштабе · вид с севера", CX, FOOTER_Y, F_S, RGB(150, 160, 190), SPACE, TC_DATUM, 0, false);
}

void drawPlanets(bool full) {
    unsigned long now = millis();
    if (full) {
        randomSeed(12345);                        // звёзды на тех же местах при каждом открытии
        for (int i = 0; i < SS_STARS; i++) {
            ss.sx[i] = random(4, W - 4);
            ss.sy[i] = random(44, 300);
            ss.sb[i] = random(60, 230);
        }
        randomSeed(micros());
        drawSolarStatic();
        ss.t0 = now;
        ss.intro = true;
        ss.drawn = false;
        ss.mx = ss.my = -100;
        ss.lastFrame = 0;
    }
    const float today = daysJ2000();

    if (ss.intro) {                               // перемотка: планеты догоняют сегодняшний день
        if (now - ss.lastFrame < 40) return;
        ss.lastFrame = now;
        float k = min(1.0f, (now - ss.t0) / (float)SS_INTRO_MS);
        float e = 1 - (1 - k) * (1 - k) * (1 - k);          // плавное торможение в конце
        float days = today - SS_INTRO_DAYS * (1 - e);
        if (!ss.drawn) {                              // первый кадр — вся сцена
            for (int i = 0; i < PLN; i++) {
                int x, y;
                planetXY(i, days, x, y);
                ss.px[i] = x;
                ss.py[i] = y;
            }
            for (int i = 0; i < PLN; i++) drawOrbit(i);
            drawSun();
            for (int i = 0; i < PLN; i++) drawPlanet(i, ss.px[i], ss.py[i]);
            ss.drawn = true;
        } else {
            for (int i = 0; i < PLN; i++) {
                int x, y;
                planetXY(i, days, x, y);
                if (x == ss.px[i] && y == ss.py[i]) continue;          // стоит на месте — не трогаем
                int ox = ss.px[i], oy = ss.py[i];
                ss.px[i] = x;
                ss.py[i] = y;
                ssRestore(ox, oy, PLANETS[i].r + (i == 5 ? 6 : 0), i); // старое место — только фон
                drawPlanet(i, x, y);
            }
        }
        if (k >= 1) {
            ss.intro = false;
            drawSolarLabels();
        }
        return;
    }

    if (now - ss.lastFrame >= 60) {               // Луна
        ss.lastFrame = now;
        ss.moonA += 0.09f;
        if (ss.moonA > 2 * PI) ss.moonA -= 2 * PI;
        drawMoon();
    }
    if (now - ss.lastSun >= 140) {                // корона Солнца
        ss.lastSun = now;
        ss.sunPhase++;
        drawCorona();
    }
    if (now - ss.lastTwinkle >= 90) {             // звёзды
        ss.lastTwinkle = now;
        int i = random(SS_STARS);
        int x = ss.sx[i], y = ss.sy[i];
        bool nearBody = abs(x - SS_CX) < 24 && abs(y - SS_CY) < 24;
        for (int p = 0; p < PLN && !nearBody; p++)
            nearBody = abs(x - ss.px[p]) <= PLANETS[p].r + 7 && abs(y - ss.py[p]) <= PLANETS[p].r + 3;
        if (!nearBody && y > 40 && y < 282) {
            ss.sb[i] = ss.sb[i] > 150 ? random(40, 110) : random(170, 255);
            tft.drawPixel(x, y, starColor(ss.sb[i]));
        }
    }
    // полночь — позиции чуть сдвинулись: перерисовать целиком
    static int lastDay = -1;
    time_t t = time(nullptr);
    int dom = localtime(&t)->tm_mday;
    if (lastDay != dom) {
        if (lastDay != -1) drawPlanets(true);
        lastDay = dom;
    }
}

void drawCurrent(bool full);
// =====================================================================
//  Окна поверх главного экрана: баланс (касание карточки баланса) и прогноз погоды
//  (касание карточки «На улице»). Любое касание закрывает окно.
// =====================================================================
enum PopKind : uint8_t { POP_NONE, POP_BALANCE, POP_PAY, POP_WEATHER, POP_WEEK };
PopKind pop = POP_NONE;

struct ForecastHour { char h[6]; int16_t t, p; WeatherIcon i; };
struct ForecastData {
    bool ok = false;
    char err[48] = "";
    int16_t temp = NO_VAL, feels = NO_VAL, hum = NO_VAL, tmax = NO_VAL, tmin = NO_VAL, pop = NO_VAL, press = NO_VAL;
    float wind = -1, gust = -1, uv = -1, psum = -1;
    long daylen = 0;
    char wdir[8] = "", desc[48] = "", rise[6] = "", set[6] = "";
    WeatherIcon icon = W_UNKNOWN;
    ForecastHour hours[8];
    int nh = 0;
} fcd;

int16_t jInt(JsonVariantConst v) { return v.isNull() ? NO_VAL : (int16_t)(v.as<int>()); }
float jFloat(JsonVariantConst v) { return v.isNull() ? -1 : v.as<float>(); }

bool fetchForecast() {
    fcd.ok = false;
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(fcd.err, "Нет Wi-Fi", sizeof(fcd.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/forecast")) {
        strlcpy(fcd.err, "Неверный адрес", sizeof(fcd.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code == 404) strlcpy(fcd.err, "Обновите сервер", sizeof(fcd.err));
        else if (code < 0) strlcpy(fcd.err, "Сервер недоступен", sizeof(fcd.err));
        else snprintf(fcd.err, sizeof(fcd.err), "Ошибка сервера: HTTP %d", code);
        http.end();
        return false;
    }
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    JsonVariantConst d = doc["data"];
    if (e || d.isNull()) {
        strlcpy(fcd.err, e ? "Ошибка ответа сервера" : "Прогноза пока нет", sizeof(fcd.err));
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

uint16_t balanceLevelColor(int days) {
    return days <= BALANCE_BAD_DAYS ? C_BAD : (days <= BALANCE_WARN_DAYS ? C_WARN : C_GOOD);
}

void balanceTile(int x, const char* label, const char* value, DetailIcon icon, uint16_t color) {
    panel(x, 50, 224, 76);
    drawDetail(icon, x + 28, 88, color == C_TEXT ? C_ACCENT : color, C_CARD);
    txt(label, x + 54, 57, F_S, C_TEXT2, C_CARD);
    useFont(F_T);
    FontId f = tft.textWidth(value) <= 160 ? F_T : F_M;
    useFont(f);
    if (tft.textWidth(value) > 160) f = F_S;
    txt(value, x + 54, f == F_S ? 89 : 80, f, color, C_CARD);
}

constexpr int PAY_BTN_X = 338, PAY_BTN_Y = 6, PAY_BTN_W = 130, PAY_BTN_H = 38;

void drawBalancePopup() {
    tft.fillScreen(C_BG);
    drawTitle("Баланс");
    calButton(PAY_BTN_X, PAY_BTN_Y, PAY_BTN_W, PAY_BTN_H, "Пополнить", C_BTN, C_ACCENT, F_S);
    const Section& source = M.balanceS;
    if (!source.has) {
        panel(12, 62, 456, 196);
        drawDetail(DI_WALLET, CX, 113, C_DIM, C_CARD);
        txt("Данных пока нет", CX, 146, F_M, C_TEXT, C_CARD, TC_DATUM);
        txt("Коснитесь, чтобы закрыть", CX, 286, F_S, C_TEXT2, C_BG, TC_DATUM);
        return;
    }
    const bool stale = !source.ok || isStale(source, STALE_BALANCE_SEC);
    const int days = balanceDays();
    const uint16_t lvl = stale ? C_DIM : balanceLevelColor(days);
    const char* status = !source.ok ? "Кабинет недоступен" : stale ? "Данные устарели" :
                         days == 0 ? "Пора пополнить" : days <= BALANCE_WARN_DAYS ? "Мало средств" : "Есть запас";
    useFont(F_S);
    int sx = 456 - tft.textWidth(status);
    tft.fillSmoothCircle(sx - 13, 25, 5, stale ? C_WARN : lvl, C_BG);
    txt(status, sx, 14, F_S, stale ? C_WARN : lvl, C_BG);
    char b[96], num[24];
    fmtNum(num, sizeof(num), M.balance, 2);
    snprintf(b, sizeof(b), "%s ₽", num);
    balanceTile(12, "На счёте", b, DI_WALLET, stale ? C_DIM : C_TEXT);
    snprintf(b, sizeof(b), "%d %s", days, plural(days, "день", "дня", "дней"));
    balanceTile(244, "Хватит на", b, DI_PAID, lvl);

    if (days && timeValid() && !stale) {
        time_t now = time(nullptr);
        struct tm last = *localtime(&now);
        last.tm_mday += days;
        last.tm_hour = 12;
        mktime(&last);
        snprintf(b, sizeof(b), "Оплачено по %d %s, %s", last.tm_mday, monthsGen[last.tm_mon], dayNames[last.tm_wday]);
    } else {
        strlcpy(b, "Запас на 30 дней", sizeof(b));
    }
    txt(b, 18, 132, F_S, C_TEXT2, C_BG);
    int covered = days < 30 ? days : 30;
    snprintf(b, sizeof(b), "%d / 30", covered);
    txt(b, 462, 132, F_S, lvl, C_BG, TR_DATUM);
    tft.fillRoundRect(18, 160, 444, 8, 4, C_LINE);
    if (covered) tft.fillRoundRect(18, 160, 444 * covered / 30, 8, 4, lvl);

    const float month = DAILY_CHARGE_RUB * 30;
    for (int i = 0; i < 2; ++i) {
        int x = 12 + i * 232;
        panel(x, 180, 224, 65);
        txt(i ? "За 30 дней" : "Расход в сутки", x + 112, 184, F_S, C_TEXT2, C_CARD, TC_DATUM);
        fmtNum(num, sizeof(num), i ? month : DAILY_CHARGE_RUB, 2);
        snprintf(b, sizeof(b), "%s ₽", num);
        txt(b, x + 112, 207, F_M, C_TEXT, C_CARD, TC_DATUM);
    }
    float need = month - M.balance;
    if (stale) strlcpy(b, "Показан последний известный баланс", sizeof(b));
    else if (need > 0.5f) {
        fmtNum(num, sizeof(num), ceilf(need), 0);
        snprintf(b, sizeof(b), "На 30 дней не хватает %s ₽", num);
    } else strlcpy(b, days >= 30 ? "Средств хватит на 30 дней" : "Запас почти на 30 дней", sizeof(b));
    txt(b, CX, 254, F_S, stale ? C_DIM : days <= BALANCE_WARN_DAYS ? lvl : C_TEXT, C_BG, TC_DATUM);
    char age[32];
    fmtAge(ageNow(source), age, sizeof(age));
    snprintf(b, sizeof(b), "Обновлено %s", age);
    txt(b, CX, 285, F_S, C_TEXT2, C_BG, TC_DATUM);
}

// Значение справа от пиктограммы, подпись на всю ширину плитки.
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
    const char* desc = fcd.desc[0] && tft.textWidth(fcd.desc) <= 168 ? fcd.desc : weatherText(fcd.icon);
    txt(desc, 106, 58, F_S, C_ACCENT, C_CARD, TC_DATUM);
    fmtTemp(t, sizeof(t), fcd.feels);
    snprintf(b, sizeof(b), "Ощущается %s", t);
    txt(b, 106, 83, F_S, C_TEXT2, C_CARD, TC_DATUM);
    tft.drawFastHLine(24, 111, 164, C_LINE);
    fmtTemp(t, sizeof(t), fcd.tmin);
    fmtTemp(u, sizeof(u), fcd.tmax);
    snprintf(b, sizeof(b), "↓ %s   ↑ %s", t, u);
    txt(b, 106, 122, F_S, C_TEXT, C_CARD, TC_DATUM);

    strlcpy(t, "—", sizeof(t));
    if (fcd.wind >= 0) fmtNum(t, sizeof(t), fcd.wind, 1);
    snprintf(b, sizeof(b), "%s м/с", t);
    char gust[32];
    strlcpy(gust, fcd.wdir, sizeof(gust));
    if (fcd.gust >= 0) {
        fmtNum(u, sizeof(u), fcd.gust, 0);
        snprintf(gust, sizeof(gust), "%s ↑ %s м/с", fcd.wdir, u);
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
        snprintf(b, sizeof(b), "%s мм", u);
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
        snprintf(b, sizeof(b), "День %ld ч %02ld мин", fcd.daylen / 3600, fcd.daylen % 3600 / 60);
        txt(b, 210, 288, F_S, C_TEXT2, C_BG);
    }
    if (fcd.uv >= 0) {
        fmtNum(t, sizeof(t), fcd.uv, 1);
        snprintf(b, sizeof(b), "УФ %s", t);
        txt(b, 466, 288, F_S, C_WARN, C_BG, TR_DATUM);
    }
}

struct WeekDay {
    int32_t count;
    int16_t temp;
    WeatherIcon icon;
    char label[6];
};
WeekDay weekDays[7];
bool weekReady = false;

bool fetchWeek() {
    if (WiFi.status() != WL_CONNECTED) return false;
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, WEEK_PORT, "/api/v1/week")) return false;
    http.setUserAgent("DIYClock/" FW_FULL);
    JsonDocument doc;
    bool ok = http.GET() == HTTP_CODE_OK && !deserializeJson(doc, http.getStream());
    http.end();
    JsonArrayConst rows = doc["days"].as<JsonArrayConst>();
    if (!ok || rows.size() != 7) return false;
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
        snprintf(b, sizeof(b), "За неделю  %s", n);
        txt(b, 28, 60, F_S, C_TEXT, C_CARD);
        fmtNum(n, sizeof(n), (total + 3) / 7, 0);
        snprintf(b, sizeof(b), "В среднем  %s", n);
        txt(b, 452, 60, F_S, C_TEXT, C_CARD, TR_DATUM);
    } else {
        snprintf(b, sizeof(b), "Данные за %d из 7 дней", known);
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

void drawPayPopup() {
    tft.fillScreen(C_BG);
    drawTitle("Пополнение");

    constexpr int QX = 16, QY = 46, QBOX = 220;
    const char* text = BILL_PAY_URL;
    uint8_t ver = qrVersionFor(strlen(text));
    if (!ver) {
        panel(QX, QY, QBOX, QBOX);
        txt("Ссылка слишком длинная", QX + QBOX / 2, QY + QBOX / 2, F_S, C_WARN, C_CARD, TC_DATUM);
    } else {
        QRCode qr;
        static uint8_t buf[420];
        qrcode_initText(&qr, buf, ver, ECC_MEDIUM, text);
        const int quiet = 2;
        int scale = QBOX / (qr.size + 2 * quiet);
        int side = scale * (qr.size + 2 * quiet);
        int ox = QX + (QBOX - side) / 2, oy = QY + (QBOX - side) / 2;
        tft.fillRoundRect(QX, QY, QBOX, QBOX, 10, 0xFFFF);
        for (int y = 0; y < qr.size; y++)
            for (int x = 0; x < qr.size; x++)
                if (qrcode_getModule(&qr, x, y))
                    tft.fillRect(ox + (x + quiet) * scale, oy + (y + quiet) * scale, scale, scale, 0x0000);
    }

    constexpr int RX = 252, RW = 212;
    txt("Наведите камеру", RX, 48, F_S, C_TEXT2);
    txt("телефона на код", RX, 68, F_S, C_TEXT2);
    panel(RX, 102, RW, 112);
    txt("Не хватает на 30 дней", RX + RW / 2, 114, F_S, C_TEXT2, C_CARD, TC_DATUM);
    char val[32];
    const bool has = M.balanceS.has;
    const bool stale = has && (!M.balanceS.ok || isStale(M.balanceS, STALE_BALANCE_SEC));
    if (!has) {
        strlcpy(val, "—", sizeof(val));
    } else {
        float need = DAILY_CHARGE_RUB * 30 - M.balance;
        if (need < 0.5f) need = 0;
        char num[24];
        fmtNum(num, sizeof(num), ceilf(need), 0);
        snprintf(val, sizeof(val), "%s ₽", num);
    }
    useFont(F_T);
    FontId vf = (has && tft.textWidth(val) > RW - 20) ? F_M : F_T;
    txt(val, RX + RW / 2, vf == F_T ? 142 : 150, vf,
        stale ? C_DIM : has ? C_TEXT : C_DIM, C_CARD, TC_DATUM);
    const char* note = !has ? "Баланс неизвестен" : stale ? "По последнему известному" :
                       (DAILY_CHARGE_RUB * 30 - M.balance > 0.5f ? "До оплаты 30 дней" : "Хватит на 30 дней");
    txt(note, RX + RW / 2, 188, F_S, stale ? C_DIM : C_TEXT2, C_CARD, TC_DATUM);
    txt("Вход в кабинет —", RX, 228, F_S, C_TEXT2);
    txt("на смартфоне", RX, 248, F_S, C_TEXT2);

    calButton(RX, 274, RW, 38, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawPopup() {
    if (pop == POP_WEEK) return drawWeek(false);
    if (pop == POP_BALANCE) drawBalancePopup();
    else if (pop == POP_PAY) drawPayPopup();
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

// =====================================================================
//  Таймер: обратный отсчёт до 24 часов. Кнопки + и − над и под часами,
//  минутами и секундами, «Старт/Пауза» и «Сброс». Пока таймер идёт (или звенит), часы не
//  уходят на главный экран по таймауту. Время вышло — экран таймера открывается сам и мигает.
// =====================================================================
struct TimerState {
    long setSec = 5 * 60;          // заданное время
    long remain = 5 * 60;          // осталось (на паузе)
    bool running = false, done = false;
    unsigned long endMs = 0;
    long shown = -1;               // что сейчас нарисовано
} tmr;

constexpr long TMR_MAX = 24L * 3600;
constexpr int TMR_DIG_Y = 100;
constexpr int TMR_PLUS_Y = 52, TMR_MINUS_Y = 160, TMR_PM_W = 94, TMR_PM_H = 38;
constexpr int TMR_BTN_Y = 220, TMR_BTN_H = 46;

long tmrLeft() {
    if (!tmr.running) return tmr.remain;
    long ms = (long)(tmr.endMs - millis());
    return ms <= 0 ? 0 : (ms + 999) / 1000;
}

// Центры групп ЧЧ, ММ, СС для кнопок +/−
constexpr int TMR_CX[] = {110, CX, 370};

void drawTimerDigits(bool force, bool visible = true) {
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
    if (force) tft.fillRoundRect(40, 206, width, 6, 3, C_LINE);
    if (progress >= 6) tft.fillRoundRect(40, 206, progress, 6, 3, tmr.done ? C_BAD : C_ACCENT);
}

void drawTimerKey(int i, bool pressed) {
    uint16_t bg = i == 6 ? (tmr.running ? C_BAD : C_ACCENT) : i < 6 && tmr.running ? C_CARD : C_BTN;
    if (pressed) bg = lerp565(bg, C_TEXT, 80);
    if (i < 6) {
        calButton(TMR_CX[i % 3] - TMR_PM_W / 2, i < 3 ? TMR_PLUS_Y : TMR_MINUS_Y,
                  TMR_PM_W, TMR_PM_H, i < 3 ? "+" : "−", bg, tmr.running ? C_DIM : C_TEXT);
    } else if (i == 6) {
        calButton(40, TMR_BTN_Y, 240, TMR_BTN_H, tmr.running ? "Пауза" : "Старт", bg, C_BG);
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
        drawScreenHeader("Таймер", "часы : минуты : секунды");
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

// Вызывается каждый проход loop(): таймер идёт и тогда, когда открыт другой экран
void tmrTick() {
    if (!tmr.running || tmrLeft() > 0) return;
    tmr.running = false;
    tmr.done = true;
    tmr.remain = tmr.setSec;
    if (dv.open) freeDayView();                        // закрыть окна — показать, что время вышло
    pop = POP_NONE;
    qs.open = nw.open = st.open = calOpen = false;
    menuOpen = false;
    current = S_TIMER;
    drawCurrent(true);
}

int timerIndex(int x, int y) {
    if (y >= TMR_BTN_Y && y < TMR_BTN_Y + TMR_BTN_H) {
        if (x >= 40 && x < 280) return 6;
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
        tmr.remain = tmr.setSec = constrain(v, 0L, TMR_MAX);
    }
    drawTimerStatus();
    drawTimerDigits(true);
}

// =====================================================================
//  Калькулятор (последний экран): + − · :, проценты, стирание последней цифры
// =====================================================================
struct CalcState {
    char entry[20] = "0";          // вводимое число
    double acc = 0;                // накопленный результат
    char op = 0;                   // ожидающая операция
    bool fresh = true;             // следующая цифра начинает новое число
    bool err = false;
    char expr[48] = "";            // строка над табло: «12 + »
} clc;

constexpr int CALC_DISP_Y = 10, CALC_DISP_H = 64;   // без заголовка — табло крупнее
constexpr int CALC_GX = 10, CALC_GY = 84, CALC_COLS = 5, CALC_ROWS = 4, CALC_GAP = 5;
constexpr int CALC_BW = (W - 2 * CALC_GX - (CALC_COLS - 1) * CALC_GAP) / CALC_COLS;
constexpr int CALC_BH = 46;
const char* const CALC_KEYS[CALC_ROWS][CALC_COLS] = {
    {"7", "8", "9", ":", "C"},
    {"4", "5", "6", "·", "←"},
    {"1", "2", "3", "−", "%"},
    {"0", ",", "00", "+", "="},
};

void calcFmt(double v, char* out, size_t n) {
    if (fabs(v) >= 1e12 || (v != 0 && fabs(v) < 1e-9)) snprintf(out, n, "%.6g", v);
    else {
        snprintf(out, n, "%.10f", v);
        char* dot = strchr(out, '.');                  // убрать хвостовые нули
        if (dot) {
            char* e = out + strlen(out) - 1;
            while (e > dot && *e == '0') *e-- = '\0';
            if (e == dot) *e = '\0';
        }
    }
    for (char* p = out; *p; p++) if (*p == '.') *p = ',';
    if (!strcmp(out, "-0")) strlcpy(out, "0", n);
}

double calcEntryVal() {
    char b[20];
    strlcpy(b, clc.entry, sizeof(b));
    for (char* p = b; *p; p++) if (*p == ',') *p = '.';
    return atof(b);
}

const char* calcOpText(char op) {
    switch (op) { case '+': return "+"; case '-': return "−"; case '*': return "·"; case '/': return ":"; }
    return "";
}

void drawCalcDisplay() {
    const char* shown = clc.err ? "Ошибка" : clc.entry;
    char b[24];
    strlcpy(b, shown, sizeof(b));
    if (!clc.err && b[0] == '-') {                     // настоящий минус вместо дефиса
        char t[24];
        snprintf(t, sizeof(t), "−%s", b + 1);
        strlcpy(b, t, sizeof(b));
    }
    txt(clc.expr, W - 28, CALC_DISP_Y + 4, F_S, C_TEXT2, C_CARD, TR_DATUM, W - 56);
    useFont(F_T);
    FontId f = tft.textWidth(b) > W - 56 ? F_M : F_T;
    txt(b, W - 28, CALC_DISP_Y + 26, f, clc.err ? C_BAD : C_TEXT, C_CARD, TR_DATUM, W - 56);
}

void drawCalcKey(int i, bool pressed) {
    int r = i / CALC_COLS, c = i % CALC_COLS;
    const char* k = CALC_KEYS[r][c];
    bool opk = c >= 3, eq = !strcmp(k, "=");
    uint16_t bg = eq ? C_ACCENT : (opk ? C_BTN : C_CARD);
    calButton(CALC_GX + c * (CALC_BW + CALC_GAP), CALC_GY + r * (CALC_BH + CALC_GAP), CALC_BW, CALC_BH, k,
              pressed ? lerp565(bg, C_TEXT, 80) : bg,
              eq ? C_BG : (c == 4 && r < 2 ? C_BAD : opk ? C_ACCENT : C_TEXT), F_M);
}

void drawCalc(bool full) {
    if (!full) return;
    drawChrome();
    panel(CALC_GX, CALC_DISP_Y - 4, W - 2 * CALC_GX, CALC_DISP_H + 8);
    for (int i = 0; i < CALC_ROWS * CALC_COLS; i++) drawCalcKey(i, false);
    drawCalcDisplay();
}

void calcApply() {                                     // acc (op) entry
    double v = calcEntryVal();
    switch (clc.op) {
        case '+': clc.acc += v; break;
        case '-': clc.acc -= v; break;
        case '*': clc.acc *= v; break;
        case '/':
            if (v == 0) { clc.err = true; return; }
            clc.acc /= v;
            break;
        default: clc.acc = v; break;
    }
}

void calcKey(const char* k) {
    if (clc.err && strcmp(k, "C")) return;             // после ошибки — только C
    if (!strcmp(k, "C")) {
        clc = CalcState();
    } else if (isdigit((unsigned char)k[0])) {
        if (clc.fresh) { strlcpy(clc.entry, "0", sizeof(clc.entry)); clc.fresh = false; }
        for (const char* p = k; *p; p++) {
            if (strlen(clc.entry) >= 14) break;
            if (!strcmp(clc.entry, "0")) clc.entry[0] = '\0';
            if (!clc.entry[0] && *p == '0' && p[1]) continue;  // «00» в начале — один ноль
            strncat(clc.entry, p, 1);
        }
        if (!clc.entry[0]) strlcpy(clc.entry, "0", sizeof(clc.entry));
    } else if (!strcmp(k, ",")) {
        if (clc.fresh) { strlcpy(clc.entry, "0", sizeof(clc.entry)); clc.fresh = false; }
        if (!strchr(clc.entry, ',')) strlcat(clc.entry, ",", sizeof(clc.entry));
    } else if (!strcmp(k, "←")) {
        if (!clc.fresh) {
            size_t n = strlen(clc.entry);
            if (n > 1 && !(n == 2 && clc.entry[0] == '-')) clc.entry[n - 1] = '\0';
            else strlcpy(clc.entry, "0", sizeof(clc.entry));
        }
    } else if (!strcmp(k, "%")) {                      // 200 + 10% = 220; без операции — /100
        double v = calcEntryVal();
        v = (clc.op == '+' || clc.op == '-') ? clc.acc * v / 100 : v / 100;
        calcFmt(v, clc.entry, sizeof(clc.entry));
        clc.fresh = true;
    } else if (!strcmp(k, "=")) {
        if (!clc.op) return;
        char a[20], b[20];
        calcFmt(clc.acc, a, sizeof(a));
        strlcpy(b, clc.entry, sizeof(b));
        calcApply();
        snprintf(clc.expr, sizeof(clc.expr), "%s %s %s =", a, calcOpText(clc.op), b);
        if (!clc.err) calcFmt(clc.acc, clc.entry, sizeof(clc.entry));
        clc.op = 0;
        clc.fresh = true;
    } else {                                           // операция
        char op = !strcmp(k, "+") ? '+' : !strcmp(k, "−") ? '-' : !strcmp(k, "·") ? '*' : '/';
        if (!clc.fresh || !clc.op) calcApply();        // цепочка: 2 + 3 + → 5 +
        if (clc.err) { drawCalcDisplay(); return; }
        clc.op = op;
        clc.fresh = true;
        char a[20];
        calcFmt(clc.acc, a, sizeof(a));
        snprintf(clc.expr, sizeof(clc.expr), "%s %s", a, calcOpText(op));
        strlcpy(clc.entry, a, sizeof(clc.entry));
    }
    drawCalcDisplay();
}

int calcIndex(int x, int y) {
    x -= CALC_GX;
    y -= CALC_GY;
    const int dx = CALC_BW + CALC_GAP, dy = CALC_BH + CALC_GAP;
    if (x < 0 || y < 0 || x / dx >= CALC_COLS || y / dy >= CALC_ROWS) return -1;
    if (x % dx >= CALC_BW || y % dy >= CALC_BH) return -1;
    return (y / dy) * CALC_COLS + x / dx;
}

void calcTap(int x, int y) {
    int i = calcIndex(x, y);
    if (i >= 0) calcKey(CALC_KEYS[i / CALC_COLS][i % CALC_COLS]);
}

// ---------- Меню экранов: панель с плитками ----------
struct MenuEntry { Screen target; uint8_t icon; const char* label; };   // target == S_COUNT → «Настройки»

int menuEntries(MenuEntry* out) {
    int n = 0;
    out[n++] = {S_CLOCK, MI_CLOCK, "Часы"};
    out[n++] = {S_TIMER, MI_TIMER, "Таймер"};
    if (festiveMode()) out[n++] = {S_NEWYEAR, MI_HOLIDAY, "Праздник"};   // только в праздник
    out[n++] = {S_PLANETS, MI_PLANETS, "Планеты"};
    out[n++] = {S_RATES, MI_RATES, "Курсы"};
    out[n++] = {S_MARKETS, MI_MARKETS, "Рынки"};
    out[n++] = {S_LOSSES, MI_LOSSES, "Потери"};
    out[n++] = {S_CALC, MI_CALC, "Калькулятор"};
    out[n++] = {S_COUNT, MI_SETTINGS, "Настройки"};
    return n;
}

// Обычная сетка: длинным подписям отведено больше места. В праздник — три равных столбца.
void menuTile(int i, int n, int& x, int& y, int& w, int& h) {
    const int edges[] = {10, 112, 218, 354, 478};
    int cols = n == 9 ? 3 : 4, col = i % cols;
    x = n == 9 ? 10 + col * 156 : edges[col];
    w = n == 9 ? 148 : edges[col + 1] - x - 8;
    h = n == 9 ? 74 : 111;
    y = (n == 9 ? 44 : 48) + i / cols * (h + (n == 9 ? 5 : 8));
}

int menuCount;
MenuEntry menuItems[9];   // состав не меняется под пальцем на границе суток

int menuIndex(int x, int y) {
    for (int i = 0; i < menuCount; i++) {
        int tx, ty, w, h;
        menuTile(i, menuCount, tx, ty, w, h);
        if (x >= tx && x < tx + w && y >= ty && y < ty + h) return i;
    }
    return y >= 282 ? 9 : -1;
}

void drawMenuTile(int i, bool pressed) {
    int x, y, w, h;
    menuTile(i, menuCount, x, y, w, h);
    const MenuEntry& item = menuItems[i];
    bool active = item.target == current;
    uint16_t bg = lerp565(C_CARD, C_ACCENT, pressed ? 82 : active ? 28 : 0);
    tft.fillSmoothRoundRect(x, y, w, h, 16, bg, C_BG);
    if (active || pressed || C_CARD == C_BG)
        tft.drawSmoothRoundRect(x, y, 16, 14, w, h, active || pressed ? C_ACCENT : C_LINE, C_BG);
    drawMenuItemIcon(item.icon, x + w / 2, y + (menuCount == 9 ? 25 : 40), bg);
    txt(item.label, x + w / 2, y + (menuCount == 9 ? 46 : 70), F_S,
        active ? C_ACCENT : C_TEXT, bg, TC_DATUM, 0, false);
}

void drawMenu() {
    tft.fillScreen(C_BG);
    drawTitle("Меню");
    for (int i = 0; i < menuCount; i++) drawMenuTile(i, false);
    calButton(CX - 80, 282, 160, 34, "← Назад", C_BTN, C_TEXT, F_S);
}

void openMenu() {
    lossUnlocked = false;
    menuCount = menuEntries(menuItems);
    menuOpen = true;
    drawCurrent(true);
}

void closeMenu() {
    menuOpen = false;
    drawCurrent(true);
}

void menuTouch(int x, int y) {
    int i = menuIndex(x, y);
    if (i < 0) return;
    if (i == 9) return closeMenu();
    menuOpen = false;
    if (menuItems[i].target == S_COUNT) return openSettings();
    current = menuItems[i].target;
    drawCurrent(true);
}

uint32_t fullDraws = 0;       // сколько раз экран перерисовывался целиком (см. loop)

void drawCurrent(bool full) {
    if (full) {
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
        case S_PLANETS:  drawPlanets(full); break;
        case S_TIMER:    drawTimer(full); break;
        case S_CALC:     drawCalc(full); break;
        case S_GRAPH:    drawGraph(full); break;
        case S_RATES:    drawRates(full); break;
        case S_MARKETS:  drawMarkets(full); break;
        case S_LOSSES:   drawLosses(full); break;
        default: break;
    }
}

// =====================================================================
//  Логотип при загрузке: циферблат с крутящимися стрелками и кольцом прогресса
// =====================================================================
constexpr int LOGO_X = CX, LOGO_Y = 112, LOGO_R = 70;

struct LogoState {
    float hourA = 300, minA = 60;     // углы стрелок, градусы от 12 часов
    float drawnH = -1, drawnM = -1;   // что сейчас нарисовано (для стирания)
    uint8_t stage = 0;
    unsigned long lastFrame = 0;
    bool shown = false;
} logo;

float clockRad(float deg) { return (deg - 90) * PI / 180; }

// Дуга кольца: углы от 12 часов по часовой (в TFT_eSPI 0° — это 6 часов)
void logoArc(int a0, int a1, uint16_t c) {
    int s = (a0 + 180) % 360, e = (a1 + 180) % 360;
    if (s < e) {
        tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, s, e, c, C_BG, true);
    } else {
        tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, s, 360, c, C_BG, true);
        if (e > 0) tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, 0, e, c, C_BG, true);
    }
}

void handTip(float a, float len, float& x, float& y) {
    x = LOGO_X + cosf(clockRad(a)) * len;
    y = LOGO_Y + sinf(clockRad(a)) * len;
}

void logoHands(float hA, float mA) {
    float x, y;
    if (logo.drawnH >= 0) {
        handTip(logo.drawnH, 28, x, y);
        tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 6, C_BG, C_BG);
        handTip(logo.drawnM, 44, x, y);
        tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 4, C_BG, C_BG);
    }
    handTip(hA, 28, x, y);
    tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 6, C_TEXT, C_BG);
    handTip(mA, 44, x, y);
    tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 4, C_TEXT, C_BG);
    tft.fillSmoothCircle(LOGO_X, LOGO_Y, 6, C_ACCENT, C_BG);
    logo.drawnH = hA;
    logo.drawnM = mA;
}

void logoBegin() {
    tft.fillScreen(C_BG);
    for (int k = 0; k < 3; k++) logoArc(k * 120 + 6, (k + 1) * 120 - 6, C_LINE);
    for (int i = 0; i < 12; i++) {
        bool major = (i % 3 == 0);
        tft.fillSmoothCircle(LOGO_X + cosf(clockRad(i * 30)) * 54, LOGO_Y + sinf(clockRad(i * 30)) * 54,
                             major ? 3 : 2, major ? C_TEXT : C_TEXT2, C_BG);
    }
    txt("DIY Часы", CX, 200, F_T, C_ACCENT, C_BG, TC_DATUM);

    char v[64];
    snprintf(v, sizeof(v), "версия %s", FW_FULL);   // на dev — с суффиксом -dev, на main — чистый X.Y.Z
    tft.fillSmoothRoundRect(CX - 108, 278, 216, 34, 16, C_CARD, C_BG);
    txt(v, CX, 283, F_S, C_TEXT2, C_CARD, TC_DATUM);

    logo.drawnH = logo.drawnM = -1;
    logo.stage = 0;
    logo.shown = true;
    logoHands(logo.hourA, logo.minA);
}

// Этапы загрузки: 0 — Wi-Fi, 1 — время, 2 — данные, 3 — готово. Пройденные дуги кольца загораются
void logoStage(uint8_t stage, const char* msg) {
    for (int k = logo.stage; k < stage && k < 3; k++) logoArc(k * 120 + 6, (k + 1) * 120 - 6, C_ACCENT);
    logo.stage = stage;
    txt(msg, CX, 244, F_S, C_TEXT2, C_BG, TC_DATUM, 420);
}

void logoTick() {
    if (!logo.shown || millis() - logo.lastFrame < 33) return;
    logo.lastFrame = millis();
    logo.minA = fmodf(logo.minA + 9, 360);
    logo.hourA = fmodf(logo.hourA + 0.75f, 360);
    logoHands(logo.hourA, logo.minA);
}

// Стрелки с разгона доезжают до настоящего времени и останавливаются
void logoFinish() {
    if (!logo.shown) return;
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    float targetM = (t->tm_min + t->tm_sec / 60.0f) * 6;
    float targetH = (t->tm_hour % 12 + t->tm_min / 60.0f) * 30;
    float m0 = logo.minA, h0 = logo.hourA;
    float dm = fmodf(targetM - m0 + 720, 360) + 360;  // минутная делает ещё круг
    float dh = fmodf(targetH - h0 + 720, 360);

    const float D = 900;
    unsigned long t0 = millis();
    while (true) {
        float p = (millis() - t0) / D;
        if (p > 1) p = 1;
        float e = 1 - powf(1 - p, 3);  // плавное торможение
        logoHands(fmodf(h0 + dh * e, 360), fmodf(m0 + dm * e, 360));
        if (p >= 1) break;
        pause(16);
    }
    pause(600);
    logo.shown = false;
}

// Ждать, пока выполняется условие, не останавливая анимацию логотипа
template <typename F>
void waitWhile(F cond, unsigned long timeoutMs) {
    unsigned long t0 = millis();
    while (cond() && millis() - t0 < timeoutMs) {
        logoTick();
        service();
    }
}

// =====================================================================
//  OTA, setup, loop
// =====================================================================
// Логотип обновления: два скрещённых гаечных ключа
// Ключ: ручка, с одной стороны рожок (открытый зев), с другой — накидное кольцо
void drawWrench(int cx, int cy, float deg, int len, uint16_t c, uint16_t bg, bool outline) {
    float a = deg * DEG_TO_RAD, ux = cosf(a), uy = sinf(a), vx = -uy, vy = ux;
    float hx = len / 2.0f;
    float x0 = cx - ux * hx, y0 = cy - uy * hx, x1 = cx + ux * hx, y1 = cy + uy * hx;
    if (outline) {                                   // зазор от нижнего ключа — «лежит сверху»
        tft.drawWideLine(x0, y0, x1, y1, 22, bg, bg);
        tft.fillSmoothCircle(x1, y1, 24, bg, bg);
        tft.fillSmoothCircle(x0, y0, 20, bg, bg);
    }
    tft.drawWideLine(x0, y0, x1, y1, 13, c, bg);     // ручка
    // рожок: диск и вырез-зев наружу
    tft.fillSmoothCircle(x1, y1, 19, c, bg);
    float jx = x1 + ux * 4, jy = y1 + uy * 4;
    tft.fillSmoothCircle(jx, jy, 7, bg, c);
    tft.fillTriangle(jx + vx * 7, jy + vy * 7, jx - vx * 7, jy - vy * 7, jx + ux * 22 + vx * 7, jy + uy * 22 + vy * 7, bg);
    tft.fillTriangle(jx - vx * 7, jy - vy * 7, jx + ux * 22 + vx * 7, jy + uy * 22 + vy * 7, jx + ux * 22 - vx * 7, jy + uy * 22 - vy * 7, bg);
    // накидное кольцо
    tft.fillSmoothCircle(x0, y0, 15, c, bg);
    tft.fillSmoothCircle(x0, y0, 7, bg, c);
}

void drawUpdateLogo(int cx, int cy) {
    drawWrench(cx, cy, 225, 132, C_TEXT2, C_BG, false);   // рожки сверху, кольца снизу
    drawWrench(cx, cy, 315, 132, C_ACCENT, C_BG, true);
}

constexpr int UPD_BAR_X = 90, UPD_BAR_Y = 252, UPD_BAR_W = W - 180, UPD_BAR_H = 10;

// Значок обратного отсчёта до возврата на главный экран: кольцо убывает, в центре — секунды
constexpr int CD_X = W - 20, CD_Y = H - 20, CD_R = 15;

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

void setupOTA() {
    ArduinoOTA.setHostname(OTA_HOSTNAME);
#ifdef OTA_PASSWORD
    ArduinoOTA.setPassword(OTA_PASSWORD);
#endif

    ArduinoOTA.onStart([]() {
        otaActive = true;
        if (dv.open) freeDayView();               // больше свободной памяти под прошивку
        tft.fillScreen(C_BG);
        tft.drawSmoothArc(CX, 108, 80, 77, 0, 360, C_LINE, C_BG, false);
        drawUpdateLogo(CX, 108);
        txt("Обновление прошивки…", CX, 200, F_M, C_TEXT, C_BG, TC_DATUM);
        tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, UPD_BAR_W, UPD_BAR_H, UPD_BAR_H / 2, C_CARD);
    });
    ArduinoOTA.onEnd([]() {
        tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, UPD_BAR_W, UPD_BAR_H, UPD_BAR_H / 2, C_GOOD);
        tft.fillRect(0, 196, W, 40, C_BG);
        txt("Готово, перезагрузка…", CX, 200, F_M, C_GOOD, C_BG, TC_DATUM);
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        int w = (int)((uint32_t)progress * UPD_BAR_W / total);
        if (w >= UPD_BAR_H) tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, w, UPD_BAR_H, UPD_BAR_H / 2, C_ACCENT);
        char pct[8];
        snprintf(pct, sizeof(pct), "%u%%", (unsigned)(progress * 100UL / total));
        txt(pct, CX, 274, F_S, C_ACCENT, C_BG, TC_DATUM, 72);
    });
    ArduinoOTA.onError([](ota_error_t) {
        otaActive = false;
        drawCurrent(true);
    });

    ArduinoOTA.begin();
}

bool timeValid() {
    return time(nullptr) > 1600000000;
}

void setup() {
    Serial.begin(74880);
    Serial.printf("\nDIY Clock %s (git %s, %s)\n", FW_FULL, FW_GIT, FW_DATE);

#if BMP_USE_SPI
    pinMode(BMP_CS_PIN, OUTPUT);       // BMP280 не должен слушать обмен с дисплеем
    digitalWrite(BMP_CS_PIN, HIGH);
#endif
    tft.init();
    tft.setRotation(1);
    tft.setTouch(touchCal);
    loadTheme();          // тема из EEPROM
    loadLossCache();      // последние потери — сразу, не дожидаясь сервера
    logoBegin();
    baroBegin();

    dht.setup(DHT_PIN, DHTesp::DHT22);

    logoStage(0, "Подключение к Wi-Fi…");
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setSleepMode(WIFI_NONE_SLEEP);   // без засыпания радио: приглашение OTA не теряется
    WiFi.setAutoReconnect(true);
    WiFi.hostname(OTA_HOSTNAME);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    waitWhile([] { return WiFi.status() != WL_CONNECTED; }, 20000UL);

    configTime(TZ_INFO, NTP_PRIMARY, NTP_FALLBACK);
    logoStage(1, WiFi.status() == WL_CONNECTED ? "Синхронизация времени…" : "Нет Wi-Fi, ждём время…");
    waitWhile([] { return !timeValid(); }, 15000UL);

    logoStage(2, "Загружаю данные…");
    readIndoor();
    readBaro();
    linkOk = fetchData();
    if (linkOk) lastSuccess = millis();
    lastFetchAttempt = millis();
    nextFetchDelay = linkOk ? FETCH_INTERVAL_MS : FETCH_RETRY_MS;
    dataVersion++;

    logoStage(3, linkOk ? "Готово" : linkErr);
    if (timeValid()) {
        logoFinish();
        current = homeScreen();
        drawCurrent(true);
    }
}

// ---------- Касания главных экранов: касание, удержание ----------
// Экраны переключаются через меню: кнопка слева снизу открывает панель с плитками.
// Касание срабатывает при отпускании. Касания карточек, часов, цитат, шарика и шестерёнки
// остаются на своих местах.
constexpr int TAP_SLOP = 18;                      // px — дрожание пальца при касании
constexpr unsigned long TOUCH_RELEASE_MS = 90;    // столько без касания — палец убран

bool weekHit(int x, int y) {
    return current == S_LOSSES && lossUnlocked && x >= 12 && x < 468 && y >= 52 && y < 128;
}

void mainTap(int tx, int ty) {
    if (menuOpen) return menuTouch(tx, ty);
    if (qs.open) return quotesTouch(tx, ty);
    if (nw.open) return netTouch(tx, ty);
    if (st.open) return settingsTouch(tx, ty);
    if (pop == POP_WEEK) {
        pop = POP_NONE;
        return drawCurrent(true);
    }
    if (pop == POP_BALANCE) {
        if (tx >= PAY_BTN_X && tx < PAY_BTN_X + PAY_BTN_W &&
            ty >= PAY_BTN_Y && ty < PAY_BTN_Y + PAY_BTN_H) {
            openPopup(POP_PAY);
            return;
        }
        return closePopup();
    }
    if (pop) return closePopup();
    if (calOpen) return calendarTouch(tx, ty);
    if (weekHit(tx, ty)) return openPopup(POP_WEEK);
    if (current == S_TIMER && tmr.done) return timerTap(tx, ty);
    if (current != S_GRAPH && tx < MENU_CORNER && ty >= MENU_TAP_Y) {   // кнопка меню слева снизу (на всех экранах кроме графиков)
        openMenu();
        return;
    }
    if (current != homeScreen() && current != S_GRAPH && ty >= HOME_TAP_Y && tx >= MENU_CORNER) {
        current = homeScreen();                   // нижняя полоса — закрыть экран и вернуться домой
        drawCurrent(true);
        return;
    }
    if (current == S_TIMER) {
        timerTap(tx, ty);
    } else if (current == S_CALC) {
        calcTap(tx, ty);
    } else if (current == S_GRAPH) {                        // графики: касание — назад на главный
        current = homeScreen();
        drawCurrent(true);
    } else if (current == S_CLOCK && ty >= CARD_Y && ty < CARD_Y + CARD_H &&
               tx >= CARD_X[1] && tx < CARD_X[1] + CARD_W) {
        current = S_GRAPH;                           // карточка «Дома» — графики за сутки
        drawCurrent(true);
    } else if (current == S_CLOCK && tx < 56 && ty < 56) {
        openQuotes();
    } else if (current == S_CLOCK && tx >= W - 56 && ty < 56) {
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

struct MainTouch {
    bool down = false, hold = false, done = false;
    int x0 = 0, y0 = 0, key = -1;
    uint32_t frame = 0;
    unsigned long lastSeen = 0;
} mt;

bool overlayOpen() {
    return menuOpen || qs.open || nw.open || st.open || pop || calOpen;
}

// Сравниваем зоны при движении пальца, даже если соседняя кнопка ближе TAP_SLOP.
int touchKey(int x, int y) {
    if (menuOpen) return menuIndex(x, y);
    if (st.open || nw.open) {
        if (st.open ? st.confirm : nw.confirm) return dialogOkHit(x, y);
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
    if (overlayOpen() || current == S_GRAPH || tmr.done) return -1;
    if (weekHit(x, y)) return 80;
    if (x < MENU_CORNER && y >= MENU_TAP_Y) return -2;
    if (y >= HOME_TAP_Y && current != homeScreen()) return -3;
    if (current == S_CALC) return calcIndex(x, y);
    if (current == S_TIMER) return timerIndex(x, y);
    if (current == S_CLOCK) {
        if (y < 56 && x < 56) return 0;
        if (y < 56 && x >= W - 56) return 1;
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

// Карточка дня обрабатывает прокрутку отдельно. Остальные экраны — по отпусканию.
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

void loop() {
    static unsigned long lastInteraction = 0;
    static unsigned long lastDht = 0;
    static unsigned long lastBaro = 0;

    if (!otaStarted && WiFi.status() == WL_CONNECTED) {
        setupOTA();
        otaStarted = true;
    }
    service();
    if (otaActive) return;

    // Сеть — не больше одного запроса за проход loop(), между ними успевает OTA.
    bool netDone = false;

    // Показания для графиков — раз в минуту на сервер
    static unsigned long lastPost = 0;
    if (timeValid() && millis() - lastPost >= SENSORS_POST_MS) {
        lastPost = millis();
        postSensors();
        netDone = true;
    }

    // Опрос сервера
    if (!netDone && millis() - lastFetchAttempt >= nextFetchDelay) {
        lastFetchAttempt = millis();
        linkOk = fetchData();
        if (linkOk) lastSuccess = millis();
        nextFetchDelay = linkOk ? FETCH_INTERVAL_MS : FETCH_RETRY_MS;
        dataVersion++;
    }

    // Датчик в комнате
    if (millis() - lastDht >= DHT_INTERVAL_MS) {
        lastDht = millis();
        readIndoor();
    }

    // Барометр
    if (millis() - lastBaro >= BMP_INTERVAL_MS) {
        lastBaro = millis();
        readBaro();
    }

    // Пока нет времени — логотип с анимацией
    if (!timeValid()) {
        if (!logo.shown) {
            logoBegin();
            logoStage(1, "Синхронизация времени…");
        }
        logoTick();
        return;
    }
    if (logo.shown) {
        logoFinish();
        current = homeScreen();
        drawCurrent(true);
    }

    static bool countdownShown = false;
    if (dv.open) {                            // карточка дня: свайпы, своя обработка касаний
        if (dayViewPoll()) {
            lastInteraction = millis();
            if (countdownShown) {             // убрать значок отсчёта поверх кнопки «Закрыть»
                countdownShown = false;
                tft.fillRect(CD_X - CD_R - 4, CD_Y - CD_R - 4, 2 * CD_R + 8, 2 * CD_R + 8, C_BG);
                if (dv.open) drawDvButtons();
            }
        }
    } else if (mainTouchPoll(countdownShown)) lastInteraction = millis();

    // Возврат на главный экран через SCREEN_TIMEOUT_MS без касаний; последние COUNTDOWN_MS —
    // обратный отсчёт в правом нижнем углу. Пока идёт тест скорости или проверка — не уходим.
    bool away = overlayOpen() || current != homeScreen();
    if (away && (sp.running || ookla.running || nw.busy || tmr.running || tmr.done)) lastInteraction = millis();   // таймер идёт — не уходим
    unsigned long idleFor = millis() - lastInteraction;
    const unsigned long idleLimit = dv.open ? DAY_VIEW_TIMEOUT_MS : SCREEN_TIMEOUT_MS;   // читать — дольше
    if (away && idleFor <= idleLimit && idleFor + COUNTDOWN_MS > idleLimit) {
        static unsigned long lastCd = 0;
        if (!countdownShown || millis() - lastCd >= 100) {
            lastCd = millis();
            countdownShown = true;
            drawCountdown(idleLimit - idleFor);
        }
    }
    if (away && idleFor > idleLimit) {
        countdownShown = false;
        if (pop) closePopup();
        else if (qs.open) closeQuotes();
        else if (nw.open) closeNet();
        else if (st.open) closeSettings();
        else if (menuOpen) closeMenu();
        else if (calOpen) {
            if (dv.open) freeDayView();
            closeCalendar();
        } else {
            current = homeScreen();       // на праздники — праздничная страница
            drawCurrent(true);
        }
    }

    tmrTick();                                // таймер считает и на других экранах

    // Кадры экрана — по таймеру, без delay(): loop() крутится свободно и не задерживает OTA
    static unsigned long lastFrame = 0;
    if (millis() - lastFrame >= 15UL) {
        lastFrame = millis();
        drawCurrent(false);
    }
}
