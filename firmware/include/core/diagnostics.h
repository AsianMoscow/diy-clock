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

// Снимки показывают только наблюдаемые точки, а не все кратковременные пики.
void diagPoint(const char* module, const char* operation);
void diagStream(const char* module, const char* operation, uint32_t frames,
                uint32_t bytes, uint32_t heap_before, uint32_t block_before);

class DiagScope {
public:
    DiagScope(const char* module, const char* operation);
    ~DiagScope();
    DiagScope(const DiagScope&) = delete;
    DiagScope& operator=(const DiagScope&) = delete;
private:
    const char* module_;
    const char* operation_;
    uint32_t heap_;
    uint32_t started_;
};
