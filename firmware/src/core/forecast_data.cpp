#include "core/forecast_data.h"

#include <string.h>

namespace binproto {

namespace {

void copy_nul(char* dst, size_t cap, const char* src) {
  size_t i = 0;
  if (src != nullptr) {
    while (i + 1 < cap && src[i] != '\0') {
      dst[i] = src[i];
      ++i;
    }
  }
  dst[i] = '\0';
}

}  // namespace

bool parse_forecast(const PayloadView& view, ForecastPayload& out) {
  if (view.size() != FORECAST_PAYLOAD_SIZE) return false;
  ForecastPayload p;
  const char* wdir = nullptr;
  const char* desc = nullptr;
  if (!view.i16(FORECAST_TEMP, p.temp) ||
      !view.i16(FORECAST_FEELS, p.feels) ||
      !view.i16(FORECAST_HUM, p.hum) ||
      !view.i16(FORECAST_TMAX, p.tmax) ||
      !view.i16(FORECAST_TMIN, p.tmin) ||
      !view.i16(FORECAST_POP, p.pop) ||
      !view.i16(FORECAST_PRESS, p.press) ||
      !view.i16(FORECAST_WIND, p.wind) ||
      !view.i16(FORECAST_GUST, p.gust) ||
      !view.i16(FORECAST_UV, p.uv) ||
      !view.i16(FORECAST_PSUM, p.psum) ||
      !view.u32(FORECAST_DAYLEN, p.daylen) ||
      !view.u8(FORECAST_ICON, p.icon) ||
      !view.u8(FORECAST_HOURS_COUNT, p.hours_count) ||
      !view.cstring(FORECAST_WDIR, FORECAST_WDIR_LEN, wdir) ||
      !view.cstring(FORECAST_DESC, FORECAST_DESC_LEN, desc) ||
      !view.u16(FORECAST_RISE, p.rise) ||
      !view.u16(FORECAST_SET, p.set)) {
    return false;
  }
  if (p.hours_count > FORECAST_HOURS_MAX) return false;
  copy_nul(p.wdir, sizeof(p.wdir), wdir);
  copy_nul(p.desc, sizeof(p.desc), desc);
  for (uint8_t i = 0; i < FORECAST_HOURS_MAX; ++i) {
    const size_t base = FORECAST_HOURS + static_cast<size_t>(i) * FORECAST_HOUR_SIZE;
    ForecastHourPayload& h = p.hours[i];
    if (!view.u16(base, h.time) ||
        !view.i16(base + 2, h.temp) ||
        !view.i16(base + 4, h.pop) ||
        !view.u8(base + 6, h.icon)) {
      return false;
    }
  }
  out = p;
  return true;
}

}  // namespace binproto
