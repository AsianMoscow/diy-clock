#include "core/net_data.h"

namespace binproto {

bool parse_net_info(const PayloadView& view, NetInfoPayload& out) {
  if (view.size() != NET_INFO_PAYLOAD_SIZE) return false;
  NetInfoPayload p;
  if (!view.u8(NET_INFO_STATE, p.state) ||
      !view.u8(NET_INFO_OK, p.ok) ||
      !view.u8(NET_INFO_TOTAL, p.total) ||
      !view.i32(NET_INFO_AGE, p.age) ||
      !view.i32(NET_INFO_UPTIME, p.uptime) ||
      !view.i32(NET_INFO_LOAD, p.load_x100)) {
    return false;
  }
  if (p.state > 3) return false;
  out = p;
  return true;
}

bool parse_net_check(const PayloadView& view, NetCheckPayload& out) {
  if (view.size() < NET_CHECK_BASE_SIZE) return false;
  NetCheckPayload p;
  if (!view.u8(NET_CHECK_INDEX, p.index) ||
      !view.u8(NET_CHECK_COUNT, p.count) ||
      !view.u8(NET_CHECK_FLAGS, p.flags) ||
      !view.u8(NET_CHECK_NAME_LEN, p.name_len) ||
      !view.i16(NET_CHECK_MS, p.ms) ||
      !view.u8(NET_CHECK_ERR_LEN, p.err_len)) {
    return false;
  }
  if (p.count < 1 || p.count > NET_CHECK_MAX || p.index >= p.count) return false;
  if ((p.flags & ~(NET_CHECK_FLAG_OK | NET_CHECK_FLAG_HAS_MS)) != 0) return false;
  const size_t total = NET_CHECK_BASE_SIZE + (size_t)p.name_len + (size_t)p.err_len;
  if (view.size() != total) return false;
  const uint8_t* name = nullptr;
  const uint8_t* err = nullptr;
  if (!view.bytes(NET_CHECK_NAME, p.name_len, name)) return false;
  if (!view.bytes(NET_CHECK_NAME + p.name_len, p.err_len, err)) return false;
  p.name = reinterpret_cast<const char*>(name);
  p.err = reinterpret_cast<const char*>(err);
  out = p;
  return true;
}

bool parse_status(const PayloadView& view, StatusPayload& out) {
  if (view.size() < STATUS_BASE_SIZE) return false;
  StatusPayload p;
  if (!view.u8(STATUS_PROTOCOL, p.protocol) ||
      !view.u8(STATUS_VERSION_LEN, p.version_len) ||
      !view.u32(STATUS_UPTIME, p.uptime)) {
    return false;
  }
  if (p.protocol != 1 || p.version_len > 63) return false;
  if (view.size() != STATUS_BASE_SIZE + (size_t)p.version_len) return false;
  const uint8_t* version = nullptr;
  if (!view.bytes(STATUS_VERSION, p.version_len, version)) return false;
  p.version = reinterpret_cast<const char*>(version);
  out = p;
  return true;
}

}  // namespace binproto
