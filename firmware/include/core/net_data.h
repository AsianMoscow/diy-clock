#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

// Чистый разбор бинарных разделов сети и состояния сервера (/api/v2/net, /status).
namespace binproto {

struct NetInfoPayload {
  uint8_t state = 0;    // 0 неизвестно, 1 ok, 2 partial, 3 down
  uint8_t ok = 0;
  uint8_t total = 0;
  int32_t age = -1;
  int32_t uptime = -1;
  int32_t load_x100 = -1;
};

struct NetCheckPayload {
  uint8_t index = 0;
  uint8_t count = 0;
  uint8_t flags = 0;
  uint8_t name_len = 0;
  uint8_t err_len = 0;
  int16_t ms = NO_VAL_I16;
  const char* name = nullptr;
  const char* err = nullptr;

  bool ok() const { return (flags & NET_CHECK_FLAG_OK) != 0; }
  bool has_ms() const { return (flags & NET_CHECK_FLAG_HAS_MS) != 0; }
};

struct StatusPayload {
  uint8_t protocol = 0;
  uint32_t uptime = 0;
  uint8_t version_len = 0;
  const char* version = nullptr;
};

bool parse_net_info(const PayloadView& view, NetInfoPayload& out);
bool parse_net_check(const PayloadView& view, NetCheckPayload& out);
bool parse_status(const PayloadView& view, StatusPayload& out);

}  // namespace binproto
