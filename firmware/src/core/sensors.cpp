#include "app/app.h"
#include "app/history_request.h"
#include "core/notifications.h"
#include "core/diagnostics.h"

static_assert(sizeof(PressureHistory) % 4 == 0, "RTC history size must be 4-byte aligned");
static_assert(RTC_OFFSET * 4 + sizeof(PressureHistory) <= 512, "RTC history does not fit");
static_assert(HIST_N * PRESSURE_SAMPLE_SEC == HISTORY_DAY_HOURS * 3600, "RTC history must cover 24h");

PressureHistory hist;

Baro baro;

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

void histRestoreFromServer() {
    if (!hist24.ok || hist24.hours != HISTORY_DAY_HOURS || hist24.points != HISTORY_DAY_POINTS ||
        !hist24.end || !hist24.step) return;
    int valid = 0;
    for (int i = 0; i < hist24.points; i++)
        if (hist24.p[i] != NO_VAL) valid++;
    if (valid < 2) return;

    PressureHistory fresh;
    memset(&fresh, 0, sizeof(fresh));
    fresh.magic = HIST_MAGIC;
    fresh.count = HIST_N;
    fresh.head = HIST_N - 1;
    const int points = hist24.points;
    const uint32_t end = hist24.end, pstep = hist24.step, slot = PRESSURE_SAMPLE_SEC;
    for (int j = 0; j < HIST_N; j++) {
        // Центр j-го 10-минутного слота совпадает с сеткой сервера.
        const uint32_t t = end - (uint32_t)(HIST_N - j) * slot + slot / 2;
        int prev = -1, next = -1;
        for (int i = 0; i < points; i++) {
            if (hist24.p[i] == NO_VAL) continue;
            const uint32_t c = end - (uint32_t)(points - i) * pstep + pstep / 2;
            if (c <= t) prev = i;
            else if (next < 0) next = i;
        }
        float mm;
        if (prev >= 0 && next >= 0) {
            const uint32_t tp = end - (uint32_t)(points - prev) * pstep + pstep / 2;
            const uint32_t tn = end - (uint32_t)(points - next) * pstep + pstep / 2;
            const float vp = hist24.p[prev] / 10.0f, vn = hist24.p[next] / 10.0f;
            mm = tn == tp ? vp : vp + (vn - vp) * (float)(t - tp) / (float)(tn - tp);
        } else if (prev >= 0) {
            mm = hist24.p[prev] / 10.0f;
        } else {
            mm = hist24.p[next] / 10.0f;   // next — первая валидная точка
        }
        const float hpa = mm / 0.750062f;
        fresh.v[j] = (uint16_t)constrain((hpa - 800.0f) * 50.0f, 0.0f, 65535.0f);
    }
    fresh.lastEpoch = end - slot / 2;      // центр последнего слота
    hist = fresh;
    histSave();
}

float histAt(int back) {
    return hist.v[(hist.head - back + HIST_N) % HIST_N] / 50.0f + 800;
}

bool pressureTrend(float& d3h) {
    if (hist.count < 2) return false;
    const int steps3h = 3 * 3600 / PRESSURE_SAMPLE_SEC;
    int span = min((int)hist.count - 1, steps3h);
    if ((uint32_t)span * PRESSURE_SAMPLE_SEC < 3600) return false;
    d3h = (histAt(0) - histAt(span)) * steps3h / span;
    return true;
}

void baroBegin() {
    DiagScope diag("FW-02", "bmp-init");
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
    if (!baro.present) notifyAdd(NT_BMP);
    histLoad();
}

void readBaro() {
    DiagScope diag("FW-02", "bmp-read");
    if (!baro.present) return;
    float pa = bmp.readPressure();
    bool ok = !isnan(pa) && pa > 30000 && pa < 120000;
    static bool wasOk = true;
    if (!ok && wasOk) notifyAdd(NT_BMP);
    wasOk = ok;
    if (ok) baro.hpa = pa / 100;
    baro.ok = ok;
    baro.version++;

    if (ok && timeValid()) {
        uint32_t now = time(nullptr);
        if (hist.count == 0 || now - hist.lastEpoch >= PRESSURE_SAMPLE_SEC) histPush(baro.hpa, now);
    }
}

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

void readIndoor() {
    DiagScope diag("FW-02", "dht-read");
    TempAndHumidity th = dht.getTempAndHumidity();
    bool ok = dht.getStatus() == DHTesp::ERROR_NONE && !isnan(th.temperature) && !isnan(th.humidity);
    static bool wasOk = true;
    if (!ok && wasOk) notifyAdd(NT_DHT);
    wasOk = ok;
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

bool postSensors() {
    if (WiFi.status() != WL_CONNECTED) return false;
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
    if (!body[0]) return false;
    char json[112];
    snprintf(json, sizeof(json), "{%s}", body);

    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/sensors")) return false;
    http.setUserAgent("DIYClock/" FW_FULL);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(json);
    http.end();
    if (code != HTTP_CODE_OK) Serial.printf("sensors POST: %d\n", code);
    return code == HTTP_CODE_OK;
}

