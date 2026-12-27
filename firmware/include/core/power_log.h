#pragma once
#include <stdint.h>
#include <string.h>

namespace PowerLog {
constexpr int base = 128, capacity = 192;
struct Header {
    uint16_t magic;
    uint8_t next, count;
};
constexpr int bytes = base + sizeof(Header) + capacity * sizeof(uint32_t);
constexpr uint32_t epoch = 1577836800UL; // 01.01.2020 UTC
struct Totals {
    uint32_t on = 0, off = 0;
    unsigned outages = 0;
};
struct HourTotals {
    uint16_t on = 0, off = 0;   // секунды внутри часа, не больше 3600
    uint8_t outages = 0;
};

// Два младших бита: питание от АКБ и начало наблюдения после разрыва.
// Метки времени с точностью до секунды, диапазон до 2054 года.
template<class Storage> class Journal {
    Storage& store;
    Header header{};
    static constexpr uint16_t magic = 0xB701;
    static int address(int slot) { return base + sizeof(Header) + slot * 4; }
    uint32_t read(int age) const {
        uint32_t value;
        store.get(address((header.next + capacity - 1 - age) % capacity), value);
        return value;
    }
    static uint32_t start(uint32_t v) { return epoch + (v >> 2); }
public:
    explicit Journal(Storage& s) : store(s) {}
    void load() {
        store.get(base, header);
        if (header.magic != magic || header.next >= capacity || header.count > capacity)
            header = {magic, 0, 0};
    }
    bool observe(uint32_t at, bool battery, bool boot) {
        if (at < epoch || at - epoch > (UINT32_MAX >> 2)) return false;
        if (header.count) {
            const uint32_t last = read(0);
            if (bool(last & 1) == battery) return false;
            if (at < start(last)) return false;
        }
        const uint32_t value = ((at - epoch) << 2) | (boot || !header.count ? 2U : 0U) | uint32_t(battery);
        store.put(address(header.next), value);
        header.next = (header.next + 1) % capacity;
        if (header.count < capacity) ++header.count;
        store.put(base, header);
        return true;
    }
    void clear() {
        header = {magic, 0, 0};
        store.put(base, header);
    }
    uint32_t since() const { return header.count ? start(read(0)) : 0; }
    // Интервалы полуоткрытые. Начало отключения учитывается ровно в одном часе.
    Totals range(uint32_t from, uint32_t to, uint32_t now) const {
        Totals result;
        uint32_t end = now;
        bool gap = false;
        for (int i = 0; i < header.count && end >= from; ++i) {
            const uint32_t v = read(i), at = start(v);
            const uint32_t left = at > from ? at : from, right = end < to ? end : to;
            if (!gap && right > left) ((v & 1) ? result.off : result.on) += right - left;
            if ((v & 3) == 1 && at >= from && at < to && at <= now) ++result.outages;
            gap = v & 2;
            end = at;
        }
        return result;
    }
    // Несколько часов подряд за один проход по журналу: буфер часов заполняется нулями.
    void hours(uint32_t from, int count, uint32_t now, HourTotals* out) const {
        for (int i = 0; i < count; ++i) out[i] = HourTotals();
        const uint32_t limit = from + uint32_t(count) * 3600UL;
        uint32_t end = now;
        bool gap = false;
        for (int i = 0; i < header.count && end >= from; ++i) {
            const uint32_t v = read(i), at = start(v);
            const uint32_t left = at > from ? at : from;
            const uint32_t right = (end < limit ? end : limit);
            if (!gap && right > left) {
                uint32_t a = left;
                while (a < right) {
                    const uint32_t idx = (a - from) / 3600;
                    const uint32_t edge = from + (idx + 1) * 3600;
                    const uint32_t b = right < edge ? right : edge;
                    const uint32_t part = b - a;
                    if (v & 1) out[idx].off += part; else out[idx].on += part;
                    a = b;
                }
            }
            if ((v & 3) == 1 && at >= from && at < limit && at <= now)
                ++out[(at - from) / 3600].outages;
            gap = v & 2;
            end = at;
        }
    }
};

void tick();
void clear();
uint32_t since();
Totals range(uint32_t from, uint32_t to, uint32_t now);
bool hours(uint32_t from, int count, uint32_t now, HourTotals* out);
}
