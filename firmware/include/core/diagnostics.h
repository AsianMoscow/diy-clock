// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Диагностика оперативной памяти ESP8266 (T-026).
#pragma once
#include <stddef.h>
#include <stdint.h>

struct HeapDiag {
    uint32_t freeNow;
    uint32_t minFree;
    uint32_t maxBlock;
    uint32_t minBlock;
    uint32_t frag;
    uint32_t samples;
    uint32_t minStack;
    uint32_t oomBlocked;
    uint8_t resetReason;
    const char* lastOp;
};

void diagBegin();
void diagSample(const char* op);
const HeapDiag& diagNow();
bool memAvailable(size_t bytes);
