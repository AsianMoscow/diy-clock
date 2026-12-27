#include "core/history_data.h"

namespace binproto {

bool parse_history_meta(const PayloadView& view, HistoryMetaPayload& out) {
  if (view.size() != HISTORY_META_PAYLOAD_SIZE) return false;
  if (!view.u32(HISTORY_META_END, out.end) ||
      !view.u32(HISTORY_META_STEP, out.step) ||
      !view.u16(HISTORY_META_POINTS, out.points) ||
      !view.u8(HISTORY_META_FIELDS, out.fields_mask)) {
    return false;
  }
  return true;
}

bool parse_history_points(const PayloadView& view, uint8_t field_count,
                          HistoryPointsPayload& out) {
  if (field_count == 0 || view.size() < 4) return false;
  uint16_t start = 0, count = 0;
  if (!view.u16(HISTORY_POINTS_START, start) ||
      !view.u16(HISTORY_POINTS_COUNT, count) || count == 0) {
    return false;
  }
  const size_t need = 4u + (size_t)count * field_count * 2u;
  if (view.size() != need) return false;
  out.start_index = start;
  out.count = count;
  return true;
}

bool history_points_i16(const PayloadView& view, uint16_t index, uint8_t field,
                        int16_t& out) {
  const size_t off = 4u + ((size_t)index * 2u + field) * 2u;
  return view.i16(off, out);
}

}  // namespace binproto
