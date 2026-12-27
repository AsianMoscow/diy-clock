// Точная раскладка HISTORY_META/HISTORY_POINTS (host-проверка).
#include <stdio.h>
#include "core/history_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t meta_small[11] = {0};
  HistoryMetaPayload m;
  ok &= check(!parse_history_meta(PayloadView(meta_small, sizeof(meta_small)), m), "meta small");
  uint8_t meta[12] = {0};
  write_u32(meta + HISTORY_META_END, 1000);
  write_u32(meta + HISTORY_META_STEP, 1800);
  write_u16(meta + HISTORY_META_POINTS, 2);
  meta[HISTORY_META_FIELDS] = HISTORY_FIELD_T | HISTORY_FIELD_P;
  ok &= check(parse_history_meta(PayloadView(meta, sizeof(meta)), m), "meta parse");
  ok &= check(m.end == 1000 && m.step == 1800 && m.points == 2 && m.fields_mask == 5, "meta values");
  uint8_t pts[12] = {0};
  write_u16(pts + HISTORY_POINTS_START, 0);
  write_u16(pts + HISTORY_POINTS_COUNT, 2);
  write_u16(pts + 4, (uint16_t)125);
  write_u16(pts + 6, (uint16_t)NO_VAL_I16);
  write_u16(pts + 8, (uint16_t)-15);
  write_u16(pts + 10, 1010);
  HistoryPointsPayload ph;
  ok &= check(parse_history_points(PayloadView(pts, sizeof(pts)), 2, ph), "points parse");
  ok &= check(ph.start_index == 0 && ph.count == 2, "points header");
  int16_t v = 0;
  ok &= check(history_points_i16(PayloadView(pts, sizeof(pts)), 0, 0, v) && v == 125, "t0");
  ok &= check(history_points_i16(PayloadView(pts, sizeof(pts)), 0, 1, v) && v == NO_VAL_I16, "p0");
  ok &= check(history_points_i16(PayloadView(pts, sizeof(pts)), 1, 0, v) && v == -15, "t1");
  ok &= check(history_points_i16(PayloadView(pts, sizeof(pts)), 1, 1, v) && v == 1010, "p1");
  ok &= check(!parse_history_points(PayloadView(pts, sizeof(pts) - 1), 2, ph), "points short");
  write_u16(pts + HISTORY_POINTS_COUNT, 0);
  ok &= check(!parse_history_points(PayloadView(pts, sizeof(pts)), 2, ph), "points zero");
  printf("history_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
