// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

static HeapDiag hd = {0, 0xFFFFFFFFu, 0, 0xFFFFFFFFu, 0, 0, 0xFFFFFFFFu, 0, 0, "старт"};

void diagPoint(const char* module, const char* operation) {
    uint32_t heap = ESP.getFreeHeap();
    uint32_t block = ESP.getMaxFreeBlockSize();
    uint32_t frag = ESP.getHeapFragmentation();
    uint32_t stack = ESP.getFreeContStack();
    Serial.printf("[DIAG] id=%s op=%s heap=%u block=%u frag=%u%% stack=%u\n",
                  module, operation, (unsigned)heap, (unsigned)block,
                  (unsigned)frag, (unsigned)stack);
}

void diagStream(const char* module, const char* operation, uint32_t frames,
                uint32_t bytes, uint32_t heap_before, uint32_t block_before) {
  const uint32_t heap = ESP.getFreeHeap();
  const uint32_t block = ESP.getMaxFreeBlockSize();
  Serial.printf("[DIAG] id=%s op=%s frames=%u bytes=%u heap=%u delta=%ld block=%u block_delta=%ld frag=%u%% stack=%u\n",
                module, operation, frames, bytes, heap,
                (long)(heap - heap_before), block,
                (long)(block - block_before), ESP.getHeapFragmentation(),
                ESP.getFreeContStack());
}

DiagScope::DiagScope(const char* module, const char* operation)
    : module_(module), operation_(operation), heap_(ESP.getFreeHeap()), started_(micros()) {
    diagPoint(module_, operation_);
}

DiagScope::~DiagScope() {
    uint32_t elapsed = micros() - started_;
    uint32_t heap = ESP.getFreeHeap();
    Serial.printf("[DIAG] id=%s op=%s done us=%u heap=%u delta=%ld block=%u frag=%u%% stack=%u\n",
                  module_, operation_, (unsigned)elapsed, (unsigned)heap,
                  (long)heap - (long)heap_, (unsigned)ESP.getMaxFreeBlockSize(),
                  (unsigned)ESP.getHeapFragmentation(), (unsigned)ESP.getFreeContStack());
}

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
