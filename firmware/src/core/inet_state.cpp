#include "core/inet_state.h"
#include "core/notifications.h"

namespace {
InetStatus cur;
NetLevel prev = NL_UNKNOWN;
bool bad = false;
unsigned long badSinceMs = 0;
}

void inetStateBegin() {
    cur.level = NL_UNKNOWN;
    cur.checkedMs = 0;
    prev = NL_UNKNOWN;
    bad = false;
    badSinceMs = 0;
}

void inetStateReport(NetLevel level) {
    if (level == NL_UNKNOWN) return;
    cur.level = level;
    cur.checkedMs = millis();

    const bool nowBad = level != NL_OK;
    if (prev == NL_UNKNOWN) {
        if (nowBad) {
            bad = true;
            badSinceMs = millis();
            notifyAdd(level == NL_DOWN ? NT_INET_DOWN : NT_INET_PARTIAL);
        }
    } else if (!bad && nowBad) {
        bad = true;
        badSinceMs = millis();
        notifyAdd(level == NL_DOWN ? NT_INET_DOWN : NT_INET_PARTIAL);
    } else if (bad && !nowBad) {
        uint32_t dur = (uint32_t)((millis() - badSinceMs) / 1000UL);
        bad = false;
        notifyAdd(NT_INET_UP, dur);
    } else if (bad && level != prev) {
        notifyAdd(level == NL_DOWN ? NT_INET_DOWN : NT_INET_PARTIAL);
    }
    prev = level;
}

const InetStatus& inetStateNow() { return cur; }
