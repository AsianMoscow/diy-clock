// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Диагностика оперативной памяти ESP8266 (T-026).
#pragma once
#include <stddef.h>
#include <stdint.h>

enum MemOp : uint8_t {
    MO_NONE = 0, MO_DATA, MO_HISTORY, MO_QUOTES, MO_FORECAST, MO_WEEK,
    MO_NET, MO_SPEED, MO_DAYVIEW, MO_COUNT
};

struct HeapDiag {
    uint32_t freeNow;
    uint32_t minFree;
    uint32_t maxBlock;
    uint32_t minBlock;
    uint32_t frag;
    uint32_t samples;
    uint32_t minStack;
    uint32_t oomBlocked;
    uint32_t oomHeap, oomBlock;   // последний отказ: общая память и непрерывный блок
    size_t oomNeed;
    uint8_t oomOp, oomReason;
    uint8_t resetReason;
    const char* lastOp;
};

void diagBegin();
void diagSample(const char* op);
void diagStage(const char* op);
const HeapDiag& diagNow();
bool memAvailable(size_t bytes, MemOp op = MO_NONE);
const char* memOpName(uint8_t op);
