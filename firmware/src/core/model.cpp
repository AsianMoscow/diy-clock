#include "app/app.h"

uint32_t dataVersion = 0;

unsigned long nextFetchDelay = 0;

unsigned long lastFetchAttempt = 0;

unsigned long lastSuccess = 0;

char linkErr[48] = "Запуск";

bool linkOk = false;

Indoor indoor;

NetSummary netSum;

Model M;

long ageNow(const Section& s) {
    if (!s.has || !s.at || !timeValid()) return -1;
    long a = (long)(time(nullptr) - (time_t)s.at);
    return a < 0 ? 0 : a;
}

bool isStale(const Section& s, long limitSec) {
    long a = ageNow(s);
    return !s.has || !s.ok || a < 0 || a > limitSec;
}

bool indoorFresh() {
    return indoor.lastOk && millis() - indoor.at < STALE_INDOOR_MS;
}

