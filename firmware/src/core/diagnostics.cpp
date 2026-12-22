// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

static HeapDiag hd = {0, 0xFFFFFFFFu, 0, 0xFFFFFFFFu, 0, 0, 0xFFFFFFFFu, 0, 0, "старт"};

void diagBegin() {
    hd.minFree = 0xFFFFFFFFu;
    hd.minBlock = 0xFFFFFFFFu;
    hd.minStack = 0xFFFFFFFFu;
    hd.oomBlocked = 0;
    hd.resetReason = ESP.getResetInfoPtr()->reason;
    hd.samples = 0;
    diagSample("старт");
}

void diagSample(const char* op) {
    uint32_t f = ESP.getFreeHeap();
    uint32_t b = ESP.getMaxFreeBlockSize();
    hd.freeNow = f;
    hd.maxBlock = b;
    hd.frag = ESP.getHeapFragmentation();
    hd.lastOp = op;
    hd.samples++;
    if (f < hd.minFree) {
        hd.minFree = f;
        Serial.printf("RAM min %u (block %u, frag %u%%) — %s\n",
                      (unsigned)f, (unsigned)b, (unsigned)hd.frag, op);
    }
    if (b < hd.minBlock) hd.minBlock = b;
    uint32_t st = ESP.getFreeContStack();
    if (st < hd.minStack) {
        hd.minStack = st;
        if (st < 768) Serial.printf("Стек: мало свободно %u байт — %s\n", (unsigned)st, op);
    }
}

const HeapDiag& diagNow() { return hd; }

bool memAvailable(size_t bytes) {
    if (ESP.getMaxFreeBlockSize() > bytes && ESP.getFreeHeap() > bytes + 2048) return true;
    hd.oomBlocked++;
    notifyAdd(NT_MEMORY);
    return false;
}
