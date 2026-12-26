#include "core/power.h"
#include "core/power_config.h"
#include "core/notifications.h"

namespace Power {
enum State { unknown, online, offline };
static State state, candidate;
static uint32_t candidateAt, lastTick, sampledAt, confirmedAt;
static uint64_t outageMs;
static bool startedOffline;

void begin() {
    lastTick = millis();
}

void tick() {
    const uint32_t now = millis();
    if (state == offline) outageMs += uint32_t(now - lastTick);
    lastTick = now;
    if (uint32_t(now - sampledAt) < POWER_SAMPLE_MS) return;
    sampledAt = now;
    const int raw = analogRead(A0);
    const State observed = raw <= POWER_OFF_RAW ? offline : raw >= POWER_ON_RAW ? online : unknown;
    if (observed != candidate) {
        candidate = observed;
        candidateAt = now;
    }
    if (candidate == unknown || candidate == state) return;
    const uint32_t elapsed = now - candidateAt;
    if (elapsed < (candidate == offline ? POWER_OFF_MS : POWER_ON_MS)) return;
    if (candidate == offline) {
        startedOffline = state == unknown;
        outageMs = elapsed;
        notifyAdd(startedOffline ? NT_POWER_BOOT : NT_POWER_DOWN);
    } else if (state == offline) {
        notifyAdd(startedOffline ? NT_POWER_BOOT_UP : NT_POWER_UP, (outageMs - elapsed) / 1000);
        outageMs = 0;
    }
    confirmedAt = candidateAt;
    state = candidate;
}

bool known() { return state != unknown; }
uint32_t changedAt() { return confirmedAt; }
bool onBattery() { return state == offline; }
unsigned long outageMinutes() { return outageMs / 60000; }
}
