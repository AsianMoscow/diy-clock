// Точная раскладка CLOCK -> ClockPayload (host-проверка без Arduino).
#include <stdio.h>
#include <string.h>
#include "core/clock_data.h"

using namespace binproto;

static bool check(bool ok, const char* name) {
  if (!ok) printf("FAIL: %s\n", name);
  return ok;
}

int main() {
  bool ok = true;
  ClockPayload p;
  uint8_t bad[CLOCK_PAYLOAD_SIZE - 1] = {0};
  ok &= check(!parse_clock(PayloadView(bad, sizeof(bad)), p), "size");

  uint8_t b[CLOCK_PAYLOAD_SIZE] = {0};
  b[CLOCK_NET_STATE] = 1; b[CLOCK_NET_OK] = 2; b[CLOCK_NET_TOTAL] = 3;
  b[CLOCK_BALANCE_HEADER] = 0x07;  // ok | has | low
  write_u32(b + CLOCK_BALANCE_HEADER + 2, 10);
  write_u32(b + CLOCK_BALANCE_VAL, 1234567u);
  b[CLOCK_WEATHER_HEADER] = 0x03;
  write_u32(b + CLOCK_WEATHER_HEADER + 2, 5);
  write_u16(b + CLOCK_WEATHER_TEMP, (uint16_t)215);
  b[CLOCK_WEATHER_ICON] = 5;
  write_u16(b + CLOCK_WEATHER_RISE, 390);
  write_u16(b + CLOCK_WEATHER_SET, 1215);
  strcpy((char*)b + CLOCK_WEATHER_DESC, "Ясно");
  b[CLOCK_RATES_HEADER] = 0x03;
  write_u32(b + CLOCK_RATES_HEADER + 2, 1);
  b[CLOCK_RATES_FIRST] = 0x01;
  write_u32(b + CLOCK_RATES_FIRST + 2, 98765);
  write_u32(b + CLOCK_RATES_FIRST + 6, (uint32_t)-123);
  write_u32(b + CLOCK_RATES_FIRST + 10, 456);
  b[CLOCK_LOSSES_HEADER] = 0x03;
  write_u32(b + CLOCK_LOSSES_HEADER + 2, 2);
  write_u32(b + CLOCK_LOSSES_DAY, 1000);
  write_u32(b + CLOCK_LOSSES_FIRST, 50);
  write_u32(b + CLOCK_LOSSES_FIRST + 4, 7);

  ok &= check(parse_clock(PayloadView(b, sizeof(b)), p), "parse");
  ok &= check(p.net_state == 1 && p.net_ok == 2 && p.net_total == 3, "net");
  ok &= check(p.balance.ok && p.balance.has && p.balance.low && p.balance.age == 10, "balance flags");
  ok &= check(p.balance_val == 1234567, "balance val");
  ok &= check(p.weather.ok && p.weather.has && !p.weather.low && p.weather.age == 5, "weather flags");
  ok &= check(p.temp == 215 && p.icon == 5, "weather values");
  ok &= check(p.rise == 390 && p.set == 1215, "weather times");
  ok &= check(strcmp(p.desc, "Ясно") == 0, "weather desc");
  ok &= check(p.rates.ok && p.rates.has && p.usd.has, "rates flags");
  ok &= check(p.usd.val == 9.8765f && p.usd.chg == -1.23f && p.usd.pct == 4.56f, "quote scale");
  ok &= check(!p.eur.has && !p.commodities.has && !p.crypto.has, "empty sections");
  ok &= check(p.losses.has && p.losses_day == 1000, "losses");
  ok &= check(p.loss_total[0] == 50 && p.loss_inc[0] == 7 && p.loss_total[1] == 0, "loss pairs");
  printf("clock_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
