#pragma once

#include <Arduino.h>
#include "core/link_health.h"

enum NoticeType : uint8_t {
    NT_NONE = 0,
    NT_WIFI,
    NT_SERVER,
    NT_HTTP,
    NT_JSON,
    NT_MEMORY,
    NT_DHT,
    NT_BMP,
    NT_LINK_UP,
    NT_HISTORY,
    NT_QUOTES,
    NT_FORECAST,
    NT_WEEK,
    NT_NETCHECK,
    NT_SPEED,
    NT_DATA,
    NT_INET_DOWN,
    NT_INET_PARTIAL,
    NT_INET_UP,
    NT_POWER_DOWN, NT_POWER_BOOT, NT_POWER_UP, NT_POWER_BOOT_UP,
};

constexpr uint8_t NOTICE_MAX = 20;
constexpr uint8_t NOTICE_UNREAD = 1;

struct Notice {
    uint32_t at;        // unix-время события, 0 если время ещё не синхронизировано
    uint32_t dur;       // длительность сбоя, сек
    uint16_t repeats;   // число одинаковых повторов подряд
    uint8_t type;       // NoticeType
    uint8_t flags;      // NOTICE_UNREAD
};

static_assert(sizeof(Notice) == 12, "Notice must stay compact");
static_assert(sizeof(Notice) * NOTICE_MAX <= 512, "Notifications must fit 512 bytes RAM");

void notifyBegin();
void notifyAdd(NoticeType type, uint32_t durSec = 0, uint8_t reason = 0);
void notifyClear();
uint8_t notifyReasonAt(uint8_t i);
void notifyMarkRead();
uint8_t notifyCount();
const Notice& notifyAt(uint8_t i);
bool notifyUnread();
uint8_t notifyUnreadCount();
uint32_t notifyVersion();
void noticeTitle(uint8_t type, char* out, size_t n);
uint16_t noticeColor(uint8_t type);
void notifyLinkEvent(const LinkEvent& ev);
