#pragma once
#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

namespace binproto {
constexpr size_t CLOCK_DESC_SIZE = 48;

struct ClockSection {
  bool ok = false;
  bool has = false;
  bool low = false;
  int32_t age = -1;
};

struct ClockQuote {
  bool has = false;
  float val = 0.0f;
  float chg = 0.0f;
  float pct = 0.0f;
};

struct ClockPayload {
  uint8_t net_state = 0;
  uint8_t net_ok = 0;
  uint8_t net_total = 0;
  ClockSection balance;
  int32_t balance_val = 0;
  ClockSection weather;
  int16_t temp = NO_VAL_I16;
  uint8_t icon = 0;
  uint16_t rise = NO_TIME_U16;
  uint16_t set = NO_TIME_U16;
  char desc[CLOCK_DESC_SIZE] = {};
  ClockSection rates;
  ClockQuote usd, eur, cny, eur_usd, usd_cny;
  ClockSection commodities;
  ClockQuote brent, wti, gas, heating;
  ClockSection crypto;
  ClockQuote btc, eth, sol, ton;
  ClockSection losses;
  int32_t losses_day = 0;
  int32_t loss_total[5] = {};
  int32_t loss_inc[5] = {};
};

bool parse_clock(const PayloadView& view, ClockPayload& out);

}  // namespace binproto
