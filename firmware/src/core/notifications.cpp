#include "app/app.h"
#include "core/notifications.h"

static Notice items[NOTICE_MAX];
static uint8_t count = 0;
static uint32_t version = 0;

void notifyBegin() {
    memset(items, 0, sizeof(items));
    count = 0;
    version++;
}

void notifyAdd(NoticeType type, uint32_t durSec) {
    if (type == NT_NONE) return;
    uint32_t now = timeValid() ? (uint32_t)time(nullptr) : 0;
    if (count && items[0].type == type) {
        if (items[0].repeats < 0xFFFF) items[0].repeats++;
        items[0].at = now;
        if (durSec) items[0].dur = durSec;
        items[0].flags |= NOTICE_UNREAD;
        version++;
        return;
    }
    uint8_t n = count < NOTICE_MAX ? count : NOTICE_MAX - 1;
    for (int i = n; i > 0; i--) items[i] = items[i - 1];
    if (count < NOTICE_MAX) count++;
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

const char* noticeTitle(uint8_t type) {
    switch (type) {
        case NT_WIFI:     return "Нет Wi-Fi";
        case NT_SERVER:   return "Сервер недоступен";
        case NT_HTTP:     return "Ошибка HTTP";
        case NT_JSON:     return "Ошибка данных";
        case NT_MEMORY:   return "Мало свободной памяти";
        case NT_DHT:      return "Датчик DHT22 не отвечает";
        case NT_BMP:      return "Датчик BMP280 не отвечает";
        case NT_LINK_UP:  return "Связь восстановлена";
        case NT_HISTORY:  return "История давления";
        case NT_QUOTES:   return "Цитаты недоступны";
        case NT_FORECAST: return "Прогноз недоступен";
        case NT_WEEK:     return "Календарь природы";
        case NT_NETCHECK: return "Проверка сети";
        case NT_SPEED:    return "Тест скорости";
        case NT_DATA:     return "Ошибка источника";
        default:          return "Событие";
    }
}

uint16_t noticeColor(uint8_t type) {
    if (type == NT_LINK_UP) return C_GOOD;
    if (type == NT_HTTP || type == NT_WIFI || type == NT_SERVER) return C_BAD;
    if (type == NT_MEMORY || type == NT_DHT || type == NT_BMP) return C_WARN;
    return C_ACCENT;
}

void notifyLinkEvent(const LinkEvent& ev) {
    if (ev.kind == LE_DOWN) {
        switch (ev.fault) {
            case LF_WIFI:   notifyAdd(NT_WIFI); break;
            case LF_SERVER: notifyAdd(NT_SERVER); break;
            case LF_HTTP:   notifyAdd(NT_HTTP); break;
            case LF_JSON:   notifyAdd(NT_JSON); break;
            case LF_MEMORY: notifyAdd(NT_MEMORY); break;
            default: break;
        }
    } else if (ev.kind == LE_UP) {
        notifyAdd(NT_LINK_UP, ev.durationSec);
    }
}
