// Проверка разбора FORECAST (host, без Arduino).
#include <stdio.h>
#include <string.h>
#include "core/forecast_data.h"

using namespace binproto;

static bool check(bool ok, const char* name) {
  if (!ok) printf("FAIL: %s\n", name);
  return ok;
}

int main() {
  bool ok = true;
  ForecastPayload p;
  uint8_t bad[FORECAST_PAYLOAD_SIZE - 1] = {0};
  ok &= check(!parse_forecast(PayloadView(bad, sizeof(bad)), p), "size");

  uint8_t b[FORECAST_PAYLOAD_SIZE] = {0};
  auto put16 = [&](size_t off, int16_t v) { write_u16(b + off, (uint16_t)v); };
  put16(FORECAST_TEMP, 215);
  put16(FORECAST_FEELS, 200);
  put16(FORECAST_HUM, 55);
  put16(FORECAST_TMAX, 300);
  put16(FORECAST_TMIN, 100);
  put16(FORECAST_POP, 40);
  put16(FORECAST_PRESS, 750);
  put16(FORECAST_WIND, 35);
  put16(FORECAST_GUST, 50);
  put16(FORECAST_UV, 12);
  put16(FORECAST_PSUM, 15);
  write_u32(b + FORECAST_DAYLEN, 43200);
  b[FORECAST_ICON] = 5;
  b[FORECAST_HOURS_COUNT] = 2;
  strcpy((char*)b + FORECAST_WDIR, "СЗ");
  strcpy((char*)b + FORECAST_DESC, "Ясно");
  write_u16(b + FORECAST_RISE, 390);
  write_u16(b + FORECAST_SET, 1215);
  write_u16(b + FORECAST_HOURS, 780);
  put16(FORECAST_HOURS + 2, 210);
  put16(FORECAST_HOURS + 4, 10);
  b[FORECAST_HOURS + 6] = 1;
  write_u16(b + FORECAST_HOURS + FORECAST_HOUR_SIZE, 840);
  put16(FORECAST_HOURS + FORECAST_HOUR_SIZE + 2, 220);
  put16(FORECAST_HOURS + FORECAST_HOUR_SIZE + 4, 20);
  b[FORECAST_HOURS + FORECAST_HOUR_SIZE + 6] = 2;

  ok &= check(parse_forecast(PayloadView(b, sizeof(b)), p), "parse");
  ok &= check(p.temp == 215 && p.feels == 200 && p.hum == 55, "temps");
  ok &= check(p.tmax == 300 && p.tmin == 100 && p.pop == 40 && p.press == 750, "range");
  ok &= check(p.wind == 35 && p.gust == 50 && p.uv == 12 && p.psum == 15, "scaled");
  ok &= check(p.daylen == 43200 && p.icon == 5 && p.hours_count == 2, "meta");
  ok &= check(strcmp(p.wdir, "СЗ") == 0 && strcmp(p.desc, "Ясно") == 0, "strings");
  ok &= check(p.rise == 390 && p.set == 1215, "sun");
  ok &= check(p.hours[0].time == 780 && p.hours[0].temp == 210 &&
              p.hours[0].pop == 10 && p.hours[0].icon == 1, "hour0");
  ok &= check(p.hours[1].time == 840 && p.hours[1].temp == 220 &&
              p.hours[1].pop == 20 && p.hours[1].icon == 2, "hour1");
  ok &= check(p.hours[2].time == 0, "hour empty");

  b[FORECAST_HOURS_COUNT] = 9;
  ok &= check(!parse_forecast(PayloadView(b, sizeof(b)), p), "too many hours");
  printf("forecast_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
