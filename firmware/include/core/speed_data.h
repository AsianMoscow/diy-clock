#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

// Чистый разбор бинарных разделов скорости (/api/v2/speed, /ookla).
namespace binproto {

struct SpeedPayload {
  bool running = false;
  bool done = false;
  int32_t cur = NO_VALUE_I32;
  int32_t avg = NO_VALUE_I32;
  int32_t mb = NO_VALUE_I32;
  int32_t sec = NO_VALUE_I32;
  uint8_t err_len = 0;
  const char* err = nullptr;
};

struct OoklaPayload {
  bool running = false;
  bool done = false;
  uint8_t phase = 0;   // 0 нет, 1 start, 2 ping, 3 download, 4 upload, 5 done
  int32_t ping = NO_VALUE_I32;
  int32_t jitter = NO_VALUE_I32;
  int32_t dl = NO_VALUE_I32;
  int32_t ul = NO_VALUE_I32;
  int32_t loss = NO_VALUE_I32;
  uint16_t progress = 0;
  uint8_t server_len = 0;
  uint8_t isp_len = 0;
  uint8_t err_len = 0;
  const char* server = nullptr;
  const char* isp = nullptr;
  const char* err = nullptr;
};

bool parse_speed(const PayloadView& view, SpeedPayload& out);
bool parse_ookla(const PayloadView& view, OoklaPayload& out);
const char* ookla_phase_name(uint8_t phase);

}  // namespace binproto
