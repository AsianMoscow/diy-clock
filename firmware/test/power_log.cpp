// Проверка без платы: c++ -std=c++14 test/power_log.cpp -o power_log_test
#include "../include/core/power_log.h"
#include <cassert>
#include <cstring>

struct Memory {
    uint8_t data[PowerLog::bytes];
    int writes = 0;
    template<class T> void get(int addr, T& v) {
        assert(addr >= PowerLog::base && addr + sizeof v <= sizeof data);
        memcpy(&v, data + addr, sizeof v);
    }
    template<class T> void put(int addr, const T& v) {
        assert(addr >= PowerLog::base && addr + sizeof v <= sizeof data);
        memcpy(data + addr, &v, sizeof v);
        ++writes;
    }
};

int main() {
    Memory mem;
    memset(mem.data, 255, sizeof mem.data);
    using Log = PowerLog::Journal<Memory>;
    Log log(mem);
    log.load();
    const uint32_t t = 1760000000;
    assert(!log.since());
    assert(log.observe(t, false, true));
    const int writes = mem.writes;
    for (int i = 1; i < 1800; ++i) assert(!log.observe(t + i, false, false));
    assert(mem.writes == writes);
    assert(log.observe(t + 1800, true, false));
    assert(log.observe(t + 3600, false, false));
    assert(log.observe(t + 3610, true, false));
    auto hour = log.range(t, t + 3600, t + 7200);
    assert(hour.on == 1800 && hour.off == 1800 && hour.outages == 1);
    auto total = log.range(t - 3600, t + 7200, t + 3700);
    assert(total.on == 1810 && total.off == 1890 && total.outages == 2);
    Log reboot(mem);
    reboot.load();
    assert(!reboot.observe(t + 3800, true, true));
    assert(reboot.since() == t + 3610);
    assert(reboot.observe(t + 4000, false, true));
    auto gap = reboot.range(t + 3610, t + 4100, t + 4100);
    assert(gap.on == 100 && !gap.off);
    for (int i = 0; i < 400; ++i)
        assert(reboot.observe(t + 4100 + i, !(i % 2), false));
    log.load();
    auto ring = log.range(t, t + 4500, t + 4500);
    assert(ring.on == 96 && ring.off == 96 && ring.outages == 96);
    // Несколько часов одним проходом должны совпасть с отдельными range().
    PowerLog::HourTotals hours[4];
    const uint32_t from = t + 3600;
    reboot.hours(from, 4, t + 5000, hours);
    for (int i = 0; i < 4; ++i) {
        const auto r = reboot.range(from + i * 3600, from + (i + 1) * 3600, t + 5000);
        assert(hours[i].on == r.on && hours[i].off == r.off && hours[i].outages == r.outages);
    }
    // Очистка журнала: старые интервалы исчезают, новая запись начинается с нуля.
    reboot.clear();
    assert(!reboot.since());
    const auto cleared = reboot.range(t, t + 10000, t + 10000);
    assert(!cleared.on && !cleared.off && !cleared.outages);
    Log afterClear(mem);
    afterClear.load();
    assert(!afterClear.since() && afterClear.observe(t + 5000, false, true));
    assert(afterClear.since() == t + 5000);
}
