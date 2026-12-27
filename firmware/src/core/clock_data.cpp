#include "core/clock_data.h"

namespace binproto {
namespace {

bool read_section(const PayloadView& v, size_t off, ClockSection& out) {
  uint8_t flags = 0;
  int32_t age = 0;
  if (!v.u8(off, flags) || !v.i32(off + 2, age)) {
    return false;
  }
  out.ok = (flags & 0x01) != 0;
  out.has = (flags & 0x02) != 0;
  out.low = (flags & 0x04) != 0;
  out.age = age;
  return true;
}

bool read_quote(const PayloadView& v, size_t off, ClockQuote& out) {
  uint8_t flags = 0;
  int32_t val = 0, chg = 0, pct = 0;
  if (!v.u8(off, flags) || !v.i32(off + 2, val) ||
      !v.i32(off + 6, chg) || !v.i32(off + 10, pct)) {
    return false;
  }
  out.has = (flags & 0x01) != 0;
  if (out.has) {
    out.val = (val == NO_VALUE_I32 ? 0 : val) / 10000.0f;
    out.chg = (chg == NO_VALUE_I32 ? 0 : chg) / 100.0f;
    out.pct = (pct == NO_VALUE_I32 ? 0 : pct) / 100.0f;
  }
  return true;
}

}  // namespace

bool parse_clock(const PayloadView& view, ClockPayload& out) {
  if (view.size() != CLOCK_PAYLOAD_SIZE) {
    return false;
  }
  if (!view.u8(CLOCK_NET_STATE, out.net_state) ||
      !view.u8(CLOCK_NET_OK, out.net_ok) ||
      !view.u8(CLOCK_NET_TOTAL, out.net_total)) {
    return false;
  }
  if (!read_section(view, CLOCK_BALANCE_HEADER, out.balance) ||
      !view.i32(CLOCK_BALANCE_VAL, out.balance_val)) {
    return false;
  }
  if (!read_section(view, CLOCK_WEATHER_HEADER, out.weather) ||
      !view.i16(CLOCK_WEATHER_TEMP, out.temp) ||
      !view.u8(CLOCK_WEATHER_ICON, out.icon) ||
      !view.u16(CLOCK_WEATHER_RISE, out.rise) ||
      !view.u16(CLOCK_WEATHER_SET, out.set)) {
    return false;
  }
  const char* desc = nullptr;
  if (!view.cstring(CLOCK_WEATHER_DESC, CLOCK_DESC_SIZE, desc)) {
    return false;
  }
  size_t dlen = 0;
  while (desc[dlen] != '\0' && dlen + 1 < sizeof(out.desc)) {
    out.desc[dlen] = desc[dlen];
    ++dlen;
  }
  out.desc[dlen] = '\0';

  if (!read_section(view, CLOCK_RATES_HEADER, out.rates) ||
      !read_quote(view, CLOCK_RATES_FIRST + 0 * QUOTE_SIZE, out.usd) ||
      !read_quote(view, CLOCK_RATES_FIRST + 1 * QUOTE_SIZE, out.eur) ||
      !read_quote(view, CLOCK_RATES_FIRST + 2 * QUOTE_SIZE, out.cny) ||
      !read_quote(view, CLOCK_RATES_FIRST + 3 * QUOTE_SIZE, out.eur_usd) ||
      !read_quote(view, CLOCK_RATES_FIRST + 4 * QUOTE_SIZE, out.usd_cny)) {
    return false;
  }
  if (!read_section(view, CLOCK_COMMODITIES_HEADER, out.commodities) ||
      !read_quote(view, CLOCK_COMMODITIES_FIRST + 0 * QUOTE_SIZE, out.brent) ||
      !read_quote(view, CLOCK_COMMODITIES_FIRST + 1 * QUOTE_SIZE, out.wti) ||
      !read_quote(view, CLOCK_COMMODITIES_FIRST + 2 * QUOTE_SIZE, out.gas) ||
      !read_quote(view, CLOCK_COMMODITIES_FIRST + 3 * QUOTE_SIZE, out.heating)) {
    return false;
  }
  if (!read_section(view, CLOCK_CRYPTO_HEADER, out.crypto) ||
      !read_quote(view, CLOCK_CRYPTO_FIRST + 0 * QUOTE_SIZE, out.btc) ||
      !read_quote(view, CLOCK_CRYPTO_FIRST + 1 * QUOTE_SIZE, out.eth) ||
      !read_quote(view, CLOCK_CRYPTO_FIRST + 2 * QUOTE_SIZE, out.sol) ||
      !read_quote(view, CLOCK_CRYPTO_FIRST + 3 * QUOTE_SIZE, out.ton)) {
    return false;
  }
  if (!read_section(view, CLOCK_LOSSES_HEADER, out.losses) ||
      !view.i32(CLOCK_LOSSES_DAY, out.losses_day)) {
    return false;
  }
  for (size_t i = 0; i < 5; ++i) {
    const size_t off = CLOCK_LOSSES_FIRST + i * LOSS_SIZE;
    if (!view.i32(off, out.loss_total[i]) || !view.i32(off + 4, out.loss_inc[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace binproto
