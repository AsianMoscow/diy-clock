#include "core/speed_data.h"

namespace binproto {

bool parse_speed(const PayloadView& view, SpeedPayload& out) {
  if (view.size() < SPEED_BASE_SIZE) return false;
  SpeedPayload p;
  uint8_t flags = 0;
  if (!view.u8(SPEED_FLAGS, flags) ||
      !view.i32(SPEED_CUR, p.cur) ||
      !view.i32(SPEED_AVG, p.avg) ||
      !view.i32(SPEED_MB, p.mb) ||
      !view.i32(SPEED_SEC, p.sec) ||
      !view.u8(SPEED_ERR_LEN, p.err_len)) {
    return false;
  }
  if ((flags & ~(SPEED_FLAG_RUNNING | SPEED_FLAG_DONE)) != 0) return false;
  if (p.err_len > 79) return false;
  if (view.size() != SPEED_BASE_SIZE + (size_t)p.err_len) return false;
  const uint8_t* err = nullptr;
  if (!view.bytes(SPEED_ERR, p.err_len, err)) return false;
  p.running = (flags & SPEED_FLAG_RUNNING) != 0;
  p.done = (flags & SPEED_FLAG_DONE) != 0;
  p.err = reinterpret_cast<const char*>(err);
  out = p;
  return true;
}

bool parse_ookla(const PayloadView& view, OoklaPayload& out) {
  if (view.size() < OOKLA_BASE_SIZE) return false;
  OoklaPayload p;
  uint8_t flags = 0;
  if (!view.u8(OOKLA_FLAGS, flags) ||
      !view.u8(OOKLA_PHASE, p.phase) ||
      !view.i32(OOKLA_PING, p.ping) ||
      !view.i32(OOKLA_JITTER, p.jitter) ||
      !view.i32(OOKLA_DL, p.dl) ||
      !view.i32(OOKLA_UL, p.ul) ||
      !view.i32(OOKLA_LOSS, p.loss) ||
      !view.u16(OOKLA_PROGRESS, p.progress) ||
      !view.u8(OOKLA_SERVER_LEN, p.server_len) ||
      !view.u8(OOKLA_ISP_LEN, p.isp_len) ||
      !view.u8(OOKLA_ERR_LEN, p.err_len)) {
    return false;
  }
  if ((flags & ~(SPEED_FLAG_RUNNING | SPEED_FLAG_DONE)) != 0) return false;
  if (p.phase > 5 || p.progress > 10000) return false;
  if (p.server_len > 63 || p.isp_len > 47 || p.err_len > 79) return false;
  const size_t total = OOKLA_STRINGS + (size_t)p.server_len + (size_t)p.isp_len + (size_t)p.err_len;
  if (view.size() != total) return false;
  const uint8_t* server = nullptr;
  const uint8_t* isp = nullptr;
  const uint8_t* err = nullptr;
  if (!view.bytes(OOKLA_STRINGS, p.server_len, server)) return false;
  if (!view.bytes(OOKLA_STRINGS + p.server_len, p.isp_len, isp)) return false;
  if (!view.bytes(OOKLA_STRINGS + p.server_len + p.isp_len, p.err_len, err)) return false;
  p.running = (flags & SPEED_FLAG_RUNNING) != 0;
  p.done = (flags & SPEED_FLAG_DONE) != 0;
  p.server = reinterpret_cast<const char*>(server);
  p.isp = reinterpret_cast<const char*>(isp);
  p.err = reinterpret_cast<const char*>(err);
  out = p;
  return true;
}

const char* ookla_phase_name(uint8_t phase) {
  switch (phase) {
    case 1:
      return "start";
    case 2:
      return "ping";
    case 3:
      return "download";
    case 4:
      return "upload";
    case 5:
      return "done";
    default:
      return "";
  }
}

}  // namespace binproto
