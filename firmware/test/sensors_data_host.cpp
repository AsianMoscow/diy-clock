#include <stdio.h>
#include "core/sensors_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t frame[MAX_FRAME_SIZE];
  SensorReading r;
  r.has_t = r.has_h = r.has_p = true;
  r.t = 23.45f;
  r.h = 56.7f;
  r.p = 1013.25f;
  size_t n = build_sensors_request(r, frame, sizeof(frame));
  ok &= check(n == HEADER_SIZE + SENSORS_REQUEST_PAYLOAD_SIZE, "frame size");
  FrameInfo fi;
  ok &= check(parse_frame(frame, n, fi) == PROTO_OK, "frame parse");
  ok &= check(fi.header.type == FT_SENSORS_REQUEST && fi.header.seq == 0 &&
              fi.header.revision == 0 && fi.last(), "frame header");
  const uint8_t* p = fi.payload;
  ok &= check(p[SENSORS_MASK] == (SENSOR_T | SENSOR_H | SENSOR_P), "mask");
  ok &= check(read_u16(p + SENSORS_T) == (uint16_t)(int16_t)2345, "t raw");
  ok &= check(read_u16(p + SENSORS_H) == 567, "h raw");
  ok &= check(read_u32(p + SENSORS_P) == 101325, "p raw");

  SensorReading only_h;
  only_h.has_h = true;
  only_h.h = 44.4f;
  n = build_sensors_request(only_h, frame, sizeof(frame));
  ok &= check(n == HEADER_SIZE + SENSORS_REQUEST_PAYLOAD_SIZE, "partial size");
  ok &= check(parse_frame(frame, n, fi) == PROTO_OK, "partial parse");
  p = fi.payload;
  ok &= check(p[SENSORS_MASK] == SENSOR_H && read_u16(p + SENSORS_H) == 444, "partial values");
  ok &= check(read_u16(p + SENSORS_T) == 0 && read_u32(p + SENSORS_P) == 0, "partial zeroes");

  SensorReading bad;
  bad.has_t = true;
  bad.t = 90.0f;
  bad.has_p = true;
  bad.p = 200.0f;
  ok &= check(build_sensors_request(bad, frame, sizeof(frame)) == 0, "out of range");
  ok &= check(build_sensors_request(SensorReading(), frame, sizeof(frame)) == 0, "empty");
  ok &= check(build_sensors_request(r, frame, 10) == 0, "small cap");
  printf("sensors_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
