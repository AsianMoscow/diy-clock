#include "app/app.h"
#include "core/power.h"
#include "core/power_log.h"
#include "core/storage.h"

namespace PowerLog {
static_assert(EE_LOSS_ADDR + sizeof(LossCache) <= base && bytes <= 4096,
              "Разделы EEPROM должны помещаться в сектор без пересечения");
static Journal<EEPROMClass> journal(EEPROM);

void tick() {
    // До первой синхронизации привязываем смены питания к millis().
    static uint32_t pending[16];
    static uint8_t count;
    static bool seen, battery, loaded, dirty;
    static uint32_t retry;
    if (!Power::known()) return;
    const uint32_t ms = millis();
    const bool changed = !seen || battery != Power::onBattery();
    if (changed) {
        seen = true;
        battery = Power::onBattery();
        if (count == 16) {
            memmove(pending, pending + 1, 15 * sizeof(uint32_t));
            --count;
        }
        pending[count++] = Power::changedAt();
    }
    if (count && timeValid()) {
        if (!eeOpened()) {
            if (!eeOpen()) return;
            journal.load();
            loaded = true;
        }
        while (count) {
            const uint32_t at = time(nullptr) - (ms - pending[0]) / 1000;
            dirty |= journal.observe(at, battery ^ ((count - 1) & 1), !loaded);
            loaded = true;
            --count;
            memmove(pending, pending + 1, count * sizeof(uint32_t));
        }
        if (!dirty) {
            eeEnd();          // только чтение: буфер сразу возвращается
            loaded = false;
        }
    }
    if (dirty && (changed || int32_t(ms - retry) >= 0)) {
        if (!eeOpened()) {
            if (!eeOpen()) {
                retry = ms + 60000;
                return;
            }
            journal.load();
            loaded = true;
        }
        dirty = !eeCommit();  // при ошибке буфер остаётся до повтора
        retry = ms + 60000;
        if (!dirty) loaded = false;
    }
}

uint32_t since() { return journal.since(); }
Totals range(uint32_t from, uint32_t to, uint32_t now) {
    if (!eeOpened()) {
        if (!eeOpen()) return {};
        journal.load();
        const Totals result = journal.range(from, to, now);
        eeEnd();
        return result;
    }
    return journal.range(from, to, now);
}
bool hours(uint32_t from, int count, uint32_t now, HourTotals* out) {
    if (!out || count <= 0) return false;
    if (!eeOpened()) {
        if (!eeOpen()) {
            memset(out, 0, sizeof(HourTotals) * count);
            return false;
        }
        journal.load();
        journal.hours(from, count, now, out);
        eeEnd();
        return true;
    }
    journal.hours(from, count, now, out);
    return true;
}
}
