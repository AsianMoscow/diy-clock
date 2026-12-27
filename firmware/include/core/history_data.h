#pragma once

#include "core/binary_protocol.h"

namespace binproto {

struct HistoryMetaPayload {
  uint32_t end = 0;
  uint32_t step = 0;
  uint16_t points = 0;
  uint8_t fields_mask = 0;
};

struct HistoryPointsPayload {
  uint16_t start_index = 0;
  uint16_t count = 0;
};

bool parse_history_meta(const PayloadView& view, HistoryMetaPayload& out);
bool parse_history_points(const PayloadView& view, uint8_t field_count,
                          HistoryPointsPayload& out);
bool history_points_i16(const PayloadView& view, uint16_t index, uint8_t field,
                        int16_t& out);

}  // namespace binproto
