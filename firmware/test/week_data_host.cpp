#include <stdio.h>
#include <string.h>
#include "core/week_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t b[WEEK_PAYLOAD_SIZE] = {0};
  b[WEEK_COUNT] = 7;
  for (int i = 0; i < 7; ++i) {
    size_t base = WEEK_ROWS + i * WEEK_ROW_SIZE;
    write_u16(b + base + 0, (uint16_t)(2026 + i));
    b[base + 2] = (uint8_t)(12 - i);
    b[base + 3] = (uint8_t)(20 + i);
    write_u32(b + base + 4, (uint32_t)(i == 6 ? -1 : (100 + i)));
    write_u16(b + base + 8, (uint16_t)(i == 0 ? NO_VAL_I16 : (-3 + i)));
    b[base + 10] = (uint8_t)(i % 8);
  }
  WeekPayload w;
  ok &= check(parse_week(PayloadView(b, sizeof(b)), w), "parse");
  ok &= check(w.rows[0].year == 2026 && w.rows[0].month == 12 && w.rows[0].day == 20, "date0");
  ok &= check(w.rows[0].count == 100 && w.rows[0].temp == NO_VAL_I16 && w.rows[0].icon == 0, "row0");
  ok &= check(w.rows[6].year == 2032 && w.rows[6].month == 6 && w.rows[6].day == 26, "date6");
  ok &= check(w.rows[6].count == -1 && w.rows[6].temp == 3 && w.rows[6].icon == 6, "row6");
  b[WEEK_COUNT] = 6;
  ok &= check(!parse_week(PayloadView(b, sizeof(b)), w), "count");
  b[WEEK_COUNT] = 7;
  ok &= check(!parse_week(PayloadView(b, sizeof(b) - 1), w), "short");
  ok &= check(!parse_week(PayloadView(b, sizeof(b) + 1), w), "long");
  printf("week_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
