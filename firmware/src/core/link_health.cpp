#include "app/app.h"
#include "core/link_health.h"

namespace {
bool confirmedDown = false;
LinkFault activeFault = LF_NONE;
uint8_t failCount = 0;
unsigned long failStartMs = 0;
bool hasEvent = false;
LinkEvent pendingEvent = {LE_NONE, LF_NONE, 0};

unsigned long lastWifiTryMs = 0;
uint8_t wifiTries = 0;
}

const char* linkFaultTitle(LinkFault fault) {
    switch (fault) {
        case LF_WIFI:   return "Нет Wi-Fi";
        case LF_SERVER: return "Сервер недоступен";
        case LF_HTTP:   return "Ошибка HTTP";
        case LF_JSON:   return "Ошибка данных";
        case LF_MEMORY: return "Мало памяти";
        default:        return "Связь восстановлена";
    }
}

void linkHealthBegin() {
    confirmedDown = false;
    activeFault = LF_NONE;
    failCount = 0;
    failStartMs = 0;
    hasEvent = false;
    pendingEvent = {LE_NONE, LF_NONE, 0};
    lastWifiTryMs = millis();
}

void linkHealthTick() {
    if (WiFi.status() == WL_CONNECTED) {
        wifiTries = 0;
        return;
    }
    unsigned long now = millis();
    if (now - lastWifiTryMs < 15000UL) return;
    lastWifiTryMs = now;
    wifiTries++;
    if (wifiTries % 4 == 0) {
        WiFi.disconnect();
        WiFi.begin(WIFI_SSID, WIFI_PASS);
    } else {
        WiFi.reconnect();
    }
}

void linkHealthReport(bool ok, LinkFault fault) {
    if (ok) {
        unsigned long now = millis();
        if (confirmedDown) {
            uint32_t dur = failStartMs ? (uint32_t)((now - failStartMs) / 1000UL) : 0;
            pendingEvent = {LE_UP, activeFault, dur};
            hasEvent = true;
            Serial.printf("Link: восстановлено после %lu с (%s)\n",
                          (unsigned long)dur, linkFaultTitle(activeFault));
            confirmedDown = false;
        }
        failCount = 0;
        failStartMs = 0;
        activeFault = LF_NONE;
        linkOk = true;
        return;
    }

    failCount = failCount < 255 ? failCount + 1 : 255;
    if (failCount == 1) failStartMs = millis();
    activeFault = fault;
    if (failCount >= LINK_FAIL_LIMIT) {
        if (!confirmedDown) {
            confirmedDown = true;
            pendingEvent = {LE_DOWN, fault, 0};
            hasEvent = true;
            Serial.printf("Link: подтверждён сбой — %s\n", linkFaultTitle(fault));
        }
        linkOk = false;
    }
    // До подтверждения сбоя linkOk не меняем: последние данные остаются на экране.
}

bool linkHealthOk() { return linkOk; }
LinkFault linkHealthFault() { return activeFault; }
uint8_t linkHealthFails() { return failCount; }

uint32_t linkHealthDownDurationSec() {
    if (!confirmedDown || !failStartMs) return 0;
    return (uint32_t)((millis() - failStartMs) / 1000UL);
}

bool linkHealthPollEvent(LinkEvent& out) {
    if (!hasEvent) return false;
    out = pendingEvent;
    hasEvent = false;
    pendingEvent = {LE_NONE, LF_NONE, 0};
    return true;
}
