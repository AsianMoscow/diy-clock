#pragma once
// Разбор бинарного кадра FORECAST (ai-agents/BINARY_API.md), без Arduino.
#include "core/binary_protocol.h"

namespace binproto {

constexpr size_t FORECAST_WDIR_LEN = 8;
constexpr size_t FORECAST_DESC_LEN = 48;

struct ForecastHourPayload {
  uint16_t time = NO_TIME_U16;
  int16_t temp = NO_VAL_I16;
  int16_t pop = NO_VAL_I16;
  uint8_t icon = 0;
};

struct ForecastPayload {
  int16_t temp = NO_VAL_I16;
  int16_t feels = NO_VAL_I16;
  int16_t hum = NO_VAL_I16;
  int16_t tmax = NO_VAL_I16;
  int16_t tmin = NO_VAL_I16;
  int16_t pop = NO_VAL_I16;
  int16_t press = NO_VAL_I16;
  int16_t wind = NO_VAL_I16;
  int16_t gust = NO_VAL_I16;
  int16_t uv = NO_VAL_I16;
  int16_t psum = NO_VAL_I16;
  uint32_t daylen = 0;
  uint8_t icon = 0;
  uint8_t hours_count = 0;
  char wdir[FORECAST_WDIR_LEN] = {};
  char desc[FORECAST_DESC_LEN] = {};
  uint16_t rise = NO_TIME_U16;
  uint16_t set = NO_TIME_U16;
  ForecastHourPayload hours[FORECAST_HOURS_MAX];
};

bool parse_forecast(const PayloadView& view, ForecastPayload& out);

}  // namespace binproto
