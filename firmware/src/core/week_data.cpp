// SPDX-License-Identifier: GPL-3.0-only
#include "core/week_data.h"

namespace binproto {
bool parse_week(const PayloadView& view, WeekPayload& out) {
  if (view.size() != WEEK_PAYLOAD_SIZE) return false;
  uint8_t count = 0;
  if (!view.u8(WEEK_COUNT, count) || count != WEEK_ROWS_COUNT) return false;
  for (size_t i = 0; i < WEEK_ROWS_COUNT; ++i) {
    const size_t base = WEEK_ROWS + i * WEEK_ROW_SIZE;
    WeekRowPayload& row = out.rows[i];
    if (!view.u16(base + 0, row.year) ||
        !view.u8(base + 2, row.month) ||
        !view.u8(base + 3, row.day) ||
        !view.i32(base + 4, row.count) ||
        !view.i16(base + 8, row.temp) ||
        !view.u8(base + 10, row.icon)) {
      return false;
    }
  }
  return true;
}
}  // namespace binproto
