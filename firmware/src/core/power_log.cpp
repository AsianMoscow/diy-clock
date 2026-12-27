#include "app/app.h"
#include "core/power.h"
#include "core/power_log.h"

namespace PowerLog {
static_assert(EE_LOSS_ADDR + sizeof(LossCache) <= base && bytes <= 4096,
              "Разделы EEPROM должны помещаться в сектор без пересечения");
static Journal<EEPROMClass> journal(EEPROM);

namespace {
// До первой синхронизации привязываем смены питания к millis().
uint32_t pending[16];
uint8_t pendingCount;
bool seen, battery, loaded, dirty;
uint32_t retry;
}  // namespace

void tick() {
    if (!Power::known()) return;
    const uint32_t ms = millis();
    const bool changed = !seen || battery != Power::onBattery();
    if (changed) {
        seen = true;
        battery = Power::onBattery();
        if (pendingCount == 16) {
            memmove(pending, pending + 1, 15 * sizeof(uint32_t));
            --pendingCount;
        }
        pending[pendingCount++] = Power::changedAt();
    }
    if (pendingCount && timeValid()) {
        if (!loaded) journal.load();
        while (pendingCount) {
            const uint32_t at = time(nullptr) - (ms - pending[0]) / 1000;
            dirty |= journal.observe(at, battery ^ ((pendingCount - 1) & 1), !loaded);
            loaded = true;
            --pendingCount;
            memmove(pending, pending + 1, pendingCount * sizeof(uint32_t));
        }
    }
    if (dirty && (changed || int32_t(ms - retry) >= 0)) {
        dirty = !EEPROM.commit();
        retry = ms + 60000;
    }
}

void clear() {
    journal.clear();
    EEPROM.commit();
    pendingCount = 0;
    seen = false;
    battery = false;
    loaded = false;
    dirty = false;
    retry = 0;
}

uint32_t since() { return journal.since(); }
Totals range(uint32_t from, uint32_t to, uint32_t now) {
    return journal.range(from, to, now);
}
bool hours(uint32_t from, int count, uint32_t now, HourTotals* out) {
    if (!out || count <= 0) return false;
    journal.hours(from, count, now, out);
    return true;
}
}
