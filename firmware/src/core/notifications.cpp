#include "app/app.h"
#include "core/notifications.h"

static Notice items[NOTICE_MAX];
static uint8_t reasons[NOTICE_MAX];
static uint8_t count = 0;
static uint32_t version = 0;

void notifyBegin() {
    memset(items, 0, sizeof(items));
    memset(reasons, 0, sizeof(reasons));
    count = 0;
    version++;
}

void notifyAdd(NoticeType type, uint32_t durSec, uint8_t reason) {
    if (type == NT_NONE) return;
    uint32_t now = timeValid() ? (uint32_t)time(nullptr) : 0;
    if (count && items[0].type == type && reasons[0] == reason) {
        if (items[0].repeats < 0xFFFF) items[0].repeats++;
        items[0].at = now;
        if (durSec) items[0].dur = durSec;
        items[0].flags |= NOTICE_UNREAD;
        version++;
        return;
    }
    uint8_t n = count < NOTICE_MAX ? count : NOTICE_MAX - 1;
    for (int i = n; i > 0; i--) {
        items[i] = items[i - 1];
        reasons[i] = reasons[i - 1];
    }
    if (count < NOTICE_MAX) count++;
    reasons[0] = reason;
    items[0].at = now;
    items[0].dur = durSec;
    items[0].repeats = 1;
    items[0].type = type;
    items[0].flags = NOTICE_UNREAD;
    version++;
}

void notifyClear() {
    count = 0;
    version++;
}

void notifyMarkRead() {
    for (uint8_t i = 0; i < count; i++) items[i].flags &= ~NOTICE_UNREAD;
    version++;
}

uint8_t notifyCount() { return count; }
uint8_t notifyReasonAt(uint8_t i) { return i < count ? reasons[i] : 0; }

const Notice& notifyAt(uint8_t i) {
    if (i >= count) i = count ? count - 1 : 0;
    return items[i];
}

bool notifyUnread() { return notifyUnreadCount() > 0; }

uint8_t notifyUnreadCount() {
    uint8_t n = 0;
    for (uint8_t i = 0; i < count; i++)
        if (items[i].flags & NOTICE_UNREAD) n++;
    return n;
}

uint32_t notifyVersion() { return version; }

void noticeTitle(uint8_t type, char* out, size_t n) {
    static const char t_wifi[] PROGMEM = "Нет Wi-Fi";
    static const char t_server[] PROGMEM = "Сервер недоступен";
    static const char t_http[] PROGMEM = "Ошибка HTTP";
    static const char t_json[] PROGMEM = "Ошибка данных";
    static const char t_mem[] PROGMEM = "Мало свободной памяти";
    static const char t_dht[] PROGMEM = "Датчик DHT22 не отвечает";
    static const char t_bmp[] PROGMEM = "Датчик BMP280 не отвечает";
    static const char t_up[] PROGMEM = "Связь восстановлена";
    static const char t_history[] PROGMEM = "История давления";
    static const char t_quotes[] PROGMEM = "Цитаты недоступны";
    static const char t_forecast[] PROGMEM = "Прогноз недоступен";
    static const char t_week[] PROGMEM = "Календарь природы";
    static const char t_net[] PROGMEM = "Проверка сети";
    static const char t_speed[] PROGMEM = "Тест скорости";
    static const char t_data[] PROGMEM = "Ошибка источника";
    static const char t_inet_down[] PROGMEM = "Интернет недоступен";
    static const char t_inet_part[] PROGMEM = "Интернет с перебоями";
    static const char t_inet_up[] PROGMEM = "Интернет восстановлен";
    static const char t_event[] PROGMEM = "Событие";
    const char* p = t_event;
    switch (type) {
        case NT_WIFI: p = t_wifi; break;
        case NT_SERVER: p = t_server; break;
        case NT_HTTP: p = t_http; break;
        case NT_JSON: p = t_json; break;
        case NT_MEMORY: p = t_mem; break;
        case NT_DHT: p = t_dht; break;
        case NT_BMP: p = t_bmp; break;
        case NT_LINK_UP: p = t_up; break;
        case NT_HISTORY: p = t_history; break;
        case NT_QUOTES: p = t_quotes; break;
        case NT_FORECAST: p = t_forecast; break;
        case NT_WEEK: p = t_week; break;
        case NT_NETCHECK: p = t_net; break;
        case NT_SPEED: p = t_speed; break;
        case NT_DATA: p = t_data; break;
        case NT_INET_DOWN: p = t_inet_down; break;
        case NT_INET_PARTIAL: p = t_inet_part; break;
        case NT_INET_UP: p = t_inet_up; break;
        case NT_POWER_DOWN: p = PSTR("Свет отключён"); break;
        case NT_POWER_BOOT: p = PSTR("Запуск без света"); break;
        case NT_POWER_UP: case NT_POWER_BOOT_UP: p = PSTR("Свет восстановлен"); break;
        default: break;
    }
    if (n) {
        strncpy_P(out, p, n - 1);
        out[n - 1] = '\0';
    }
}

uint16_t noticeColor(uint8_t type) {
    if (type == NT_LINK_UP || type == NT_INET_UP) return C_GOOD;
    if (type == NT_HTTP || type == NT_WIFI || type == NT_SERVER || type == NT_INET_DOWN) return C_BAD;
    if (type == NT_MEMORY || type == NT_DHT || type == NT_BMP || type == NT_INET_PARTIAL) return C_WARN;
    return C_ACCENT;
}

void notifyLinkEvent(const LinkEvent& ev) {
    if (ev.kind == LE_DOWN) {
        switch (ev.fault) {
            case LF_WIFI:   notifyAdd(NT_WIFI); break;
            case LF_SERVER: notifyAdd(NT_SERVER); break;
            case LF_HTTP:   notifyAdd(NT_HTTP); break;
            case LF_JSON:   notifyAdd(NT_JSON); break;
            case LF_MEMORY: break;   // причина уже показана в memAvailable()
            default: break;
        }
    } else if (ev.kind == LE_UP) {
        notifyAdd(NT_LINK_UP, ev.durationSec);
    }
}
