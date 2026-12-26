#include "core/sensors_data.h"

#include <string.h>

namespace binproto {

namespace {

int32_t round_scaled(float value, float scale) {
  const float scaled = value * scale;
  return scaled >= 0.0f ? (int32_t)(scaled + 0.5f) : (int32_t)(scaled - 0.5f);
}

}  // namespace

size_t build_sensors_request(const SensorReading& reading, uint8_t* out, size_t cap) {
  uint8_t payload[SENSORS_REQUEST_PAYLOAD_SIZE];
  memset(payload, 0, sizeof(payload));
  uint8_t mask = 0;

  if (reading.has_t) {
    const int32_t raw = round_scaled(reading.t, 100.0f);
    if (raw >= -4000 && raw <= 8000) {
      mask |= SENSOR_T;
      write_u16(payload + SENSORS_T, (uint16_t)(int16_t)raw);
    }
  }
  if (reading.has_h) {
    const int32_t raw = round_scaled(reading.h, 10.0f);
    if (raw >= 0 && raw <= 1000) {
      mask |= SENSOR_H;
      write_u16(payload + SENSORS_H, (uint16_t)raw);
    }
  }
  if (reading.has_p) {
    const int32_t raw = round_scaled(reading.p, 100.0f);
    if (raw >= 30000 && raw <= 120000) {
      mask |= SENSOR_P;
      write_u32(payload + SENSORS_P, (uint32_t)raw);
    }
  }
  if (mask == 0) return 0;
  payload[SENSORS_MASK] = mask;
  FrameStatus status = PROTO_OK;
  return build_frame(out, cap, FT_SENSORS_REQUEST, payload,
                     (uint16_t)SENSORS_REQUEST_PAYLOAD_SIZE, 0, 0, true, &status);
}

}  // namespace binproto
