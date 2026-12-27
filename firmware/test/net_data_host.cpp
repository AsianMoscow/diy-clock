#include <stdio.h>
#include <string.h>
#include "core/net_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t info[NET_INFO_PAYLOAD_SIZE] = {0};
  info[NET_INFO_STATE] = 2;
  info[NET_INFO_OK] = 3;
  info[NET_INFO_TOTAL] = 4;
  write_u32(info + NET_INFO_AGE, (uint32_t)17);
  write_u32(info + NET_INFO_UPTIME, (uint32_t)3600);
  write_u32(info + NET_INFO_LOAD, (uint32_t)(int32_t)-1);
  NetInfoPayload ni;
  ok &= check(parse_net_info(PayloadView(info, sizeof(info)), ni), "info parse");
  ok &= check(ni.state == 2 && ni.ok == 3 && ni.total == 4 && ni.age == 17 &&
              ni.uptime == 3600 && ni.load_x100 == -1, "info values");
  info[0] = 4;
  ok &= check(!parse_net_info(PayloadView(info, sizeof(info)), ni), "info state");
  ok &= check(!parse_net_info(PayloadView(info, sizeof(info) - 1), ni), "info short");

  uint8_t chk[NET_CHECK_BASE_SIZE + 3 + 5] = {0};
  chk[NET_CHECK_INDEX] = 1;
  chk[NET_CHECK_COUNT] = 2;
  chk[NET_CHECK_FLAGS] = NET_CHECK_FLAG_OK | NET_CHECK_FLAG_HAS_MS;
  chk[NET_CHECK_NAME_LEN] = 3;
  write_u16(chk + NET_CHECK_MS, (uint16_t)(int16_t)42);
  chk[NET_CHECK_ERR_LEN] = 5;
  memcpy(chk + NET_CHECK_NAME, "DNS", 3);
  memcpy(chk + NET_CHECK_NAME + 3, "error", 5);
  NetCheckPayload nc;
  ok &= check(parse_net_check(PayloadView(chk, sizeof(chk)), nc), "check parse");
  ok &= check(nc.index == 1 && nc.count == 2 && nc.ok() && nc.has_ms() && nc.ms == 42, "check flags");
  ok &= check(nc.name_len == 3 && memcmp(nc.name, "DNS", 3) == 0, "check name");
  ok &= check(nc.err_len == 5 && memcmp(nc.err, "error", 5) == 0, "check err");
  chk[NET_CHECK_COUNT] = 1;
  ok &= check(!parse_net_check(PayloadView(chk, sizeof(chk)), nc), "check index");
  chk[NET_CHECK_COUNT] = 2;
  chk[NET_CHECK_FLAGS] = 0x80;
  ok &= check(!parse_net_check(PayloadView(chk, sizeof(chk)), nc), "check flags");
  chk[NET_CHECK_FLAGS] = 0;
  ok &= check(!parse_net_check(PayloadView(chk, sizeof(chk) - 1), nc), "check short");
  ok &= check(!parse_net_check(PayloadView(chk, sizeof(chk) + 1), nc), "check long");

  uint8_t st[STATUS_BASE_SIZE + 5] = {0};
  st[STATUS_PROTOCOL] = 1;
  st[STATUS_VERSION_LEN] = 5;
  write_u32(st + STATUS_UPTIME, 99);
  memcpy(st + STATUS_VERSION, "4.9.1", 5);
  StatusPayload sp;
  ok &= check(parse_status(PayloadView(st, sizeof(st)), sp), "status parse");
  ok &= check(sp.protocol == 1 && sp.uptime == 99 && sp.version_len == 5 &&
              memcmp(sp.version, "4.9.1", 5) == 0, "status values");
  st[STATUS_PROTOCOL] = 2;
  ok &= check(!parse_status(PayloadView(st, sizeof(st)), sp), "status proto");
  st[STATUS_PROTOCOL] = 1;
  ok &= check(!parse_status(PayloadView(st, sizeof(st) - 1), sp), "status short");
  printf("net_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
