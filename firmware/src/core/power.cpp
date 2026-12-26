#include "core/power.h"
#include "core/power_config.h"

namespace Power {
static bool battery, candidate;
static unsigned long changedAt, sampledAt, lastTick, elapsedMs, elapsedMinutes;
static float filtered;
static bool sampled;

void begin() {
    pinMode(POWER_DETECT_PIN, INPUT);
    battery = candidate = digitalRead(POWER_DETECT_PIN) == LOW;
    changedAt = lastTick = millis();
}

void tick() {
    const unsigned long now = millis();
    if (battery) {
        // Накапливаем время с обработкой переполнения millis().
        unsigned long delta = now - lastTick;
        elapsedMinutes += delta / 60000UL;
        elapsedMs += delta % 60000UL;
        if (elapsedMs >= 60000UL) { ++elapsedMinutes; elapsedMs -= 60000UL; }
    }
    lastTick = now;
    bool observed = digitalRead(POWER_DETECT_PIN) == LOW;
    if (observed != candidate) { candidate = observed; changedAt = now; }
    if (candidate != battery && now - changedAt >= POWER_DEBOUNCE_MS) {
        battery = candidate;
        elapsedMs = elapsedMinutes = 0;
        if (battery) elapsedMs = now - changedAt;
    }
    if (!sampled || now - sampledAt >= POWER_SAMPLE_MS) {
        sampledAt = now;
        float raw = analogRead(A0);
        filtered = sampled ? filtered * 0.875f + raw * 0.125f : raw;
        sampled = true;
    }
}

bool onBattery() { return battery; }
unsigned percent() {
    float volts = filtered * POWER_ADC_FULL_SCALE_V * POWER_BATTERY_DIVIDER / 1023.0f;
    float value = (volts - POWER_EMPTY_V) * 100.0f / (POWER_FULL_V - POWER_EMPTY_V);
    return (unsigned)constrain(value, 0.0f, 100.0f);
}
unsigned long outageMinutes() { return elapsedMinutes; }
}
