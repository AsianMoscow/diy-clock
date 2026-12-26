// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#pragma once
#include <stddef.h>
#include <stdint.h>

// Единый владелец буфера EEPROM (900 байт). Между операциями буфер закрыт.
bool eeOpen();
bool eeOpened();
void eeEnd();
bool eeCommit();
bool eeReadBlock(int addr, void* out, size_t len);
bool eeWriteBlock(int addr, const void* data, size_t len);
