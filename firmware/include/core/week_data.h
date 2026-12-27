// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#include "core/binary_protocol.h"

namespace binproto {
constexpr uint8_t WEEK_ROWS_COUNT = 7;

struct WeekRowPayload {
  uint16_t year = 0;
  uint8_t month = 0;
  uint8_t day = 0;
  int32_t count = -1;
  int16_t temp = NO_VAL_I16;
  uint8_t icon = 0;
};

struct WeekPayload {
  WeekRowPayload rows[WEEK_ROWS_COUNT];
};

bool parse_week(const PayloadView& view, WeekPayload& out);
}  // namespace binproto
