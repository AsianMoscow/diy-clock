// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

static HeapDiag hd = {};

void diagBegin() {
    hd.minFree = 0xFFFFFFFFu;
    hd.minBlock = 0xFFFFFFFFu;
    hd.minStack = 0xFFFFFFFFu;
    hd.oomBlocked = 0;
    hd.oomHeap = hd.oomBlock = 0;
    hd.oomNeed = 0;
    hd.oomOp = MO_NONE;
    hd.oomReason = 0;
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

void diagStage(const char* op) {
    diagSample(op);
    Serial.printf("[RAM] %s: свободно %u, блок %u, фрагм. %u%%, стек %u\n", op,
                  (unsigned)hd.freeNow, (unsigned)hd.maxBlock, (unsigned)hd.frag,
                  (unsigned)ESP.getFreeContStack());
}

const HeapDiag& diagNow() { return hd; }

const char* memOpName(uint8_t op) {
    switch (op) {
        case MO_DATA: return "данные сервера";
        case MO_HISTORY: return "история датчиков";
        case MO_QUOTES: return "цитаты";
        case MO_FORECAST: return "прогноз погоды";
        case MO_WEEK: return "календарь природы";
        case MO_NET: return "проверка сети";
        case MO_SPEED: return "тест скорости";
        case MO_DAYVIEW: return "карточка дня";
        default: return "операция";
    }
}

static uint8_t memFails[MO_COUNT];

bool memAvailable(size_t bytes, MemOp op) {
    const uint32_t f = ESP.getFreeHeap(), b = ESP.getMaxFreeBlockSize();
    if (b > bytes && f > bytes + 2048) {
        if (op < MO_COUNT) memFails[op] = 0;
        return true;
    }
    hd.oomBlocked++;
    hd.oomHeap = f;
    hd.oomBlock = b;
    hd.oomNeed = bytes;
    hd.oomOp = op;
    hd.oomReason = b <= bytes ? 2 : 1;
    Serial.printf("RAM: отказ %s: нужно %u, heap %u, block %u, причина %u\n",
                  memOpName(op), (unsigned)bytes, (unsigned)f, (unsigned)b,
                  (unsigned)hd.oomReason);
    // Кратковременная нехватка после запуска не должна сразу пугать уведомлением.
    if (op < MO_COUNT && ++memFails[op] >= 3) notifyAdd(NT_MEMORY, 0, op);
    return false;
}
