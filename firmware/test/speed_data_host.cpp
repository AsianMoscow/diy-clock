#include <stdio.h>
#include <string.h>
#include "core/speed_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t sp[SPEED_BASE_SIZE + 3] = {0};
  sp[SPEED_FLAGS] = SPEED_FLAG_RUNNING | SPEED_FLAG_DONE;
  write_u32(sp + SPEED_CUR, (uint32_t)(int32_t)843);
  write_u32(sp + SPEED_AVG, (uint32_t)(int32_t)930);
  write_u32(sp + SPEED_MB, (uint32_t)(int32_t)1049);
  write_u32(sp + SPEED_SEC, (uint32_t)(int32_t)90);
  sp[SPEED_ERR_LEN] = 3;
  memcpy(sp + SPEED_ERR, "bad", 3);
  SpeedPayload s;
  ok &= check(parse_speed(PayloadView(sp, sizeof(sp)), s), "speed parse");
  ok &= check(s.running && s.done && s.cur == 843 && s.avg == 930 && s.mb == 1049 &&
              s.sec == 90 && s.err_len == 3 && memcmp(s.err, "bad", 3) == 0, "speed values");
  sp[SPEED_FLAGS] = 0x80;
  ok &= check(!parse_speed(PayloadView(sp, sizeof(sp)), s), "speed flags");
  sp[SPEED_FLAGS] = 0;
  ok &= check(!parse_speed(PayloadView(sp, sizeof(sp) - 1), s), "speed short");
  ok &= check(!parse_speed(PayloadView(sp, sizeof(sp) + 1), s), "speed long");

  uint8_t oo[OOKLA_STRINGS + 3 + 2 + 2] = {0};
  oo[OOKLA_FLAGS] = SPEED_FLAG_RUNNING;
  oo[OOKLA_PHASE] = 5;
  write_u32(oo + OOKLA_PING, (uint32_t)(int32_t)489);
  write_u32(oo + OOKLA_JITTER, (uint32_t)(int32_t)46);
  write_u32(oo + OOKLA_DL, (uint32_t)(int32_t)833);
  write_u32(oo + OOKLA_UL, (uint32_t)(int32_t)962);
  write_u32(oo + OOKLA_LOSS, (uint32_t)NO_VALUE_I32);
  write_u16(oo + OOKLA_PROGRESS, 10000);
  oo[OOKLA_SERVER_LEN] = 3;
  oo[OOKLA_ISP_LEN] = 2;
  oo[OOKLA_ERR_LEN] = 2;
  memcpy(oo + OOKLA_STRINGS, "srv", 3);
  memcpy(oo + OOKLA_STRINGS + 3, "is", 2);
  memcpy(oo + OOKLA_STRINGS + 5, "er", 2);
  OoklaPayload o;
  ok &= check(parse_ookla(PayloadView(oo, sizeof(oo)), o), "ookla parse");
  ok &= check(o.running && !o.done && o.phase == 5 && o.ping == 489 && o.dl == 833 &&
              o.loss == NO_VALUE_I32 && o.progress == 10000, "ookla values");
  ok &= check(o.server_len == 3 && memcmp(o.server, "srv", 3) == 0 &&
              o.isp_len == 2 && memcmp(o.isp, "is", 2) == 0 &&
              o.err_len == 2 && memcmp(o.err, "er", 2) == 0, "ookla strings");
  ok &= check(strcmp(ookla_phase_name(0), "") == 0 && strcmp(ookla_phase_name(1), "start") == 0 &&
              strcmp(ookla_phase_name(3), "download") == 0 && strcmp(ookla_phase_name(5), "done") == 0,
              "ookla phase names");
  ok &= check(!parse_ookla(PayloadView(oo, sizeof(oo) - 1), o), "ookla short");
  oo[OOKLA_PHASE] = 6;
  ok &= check(!parse_ookla(PayloadView(oo, sizeof(oo)), o), "ookla phase");
  oo[OOKLA_PHASE] = 5;
  write_u16(oo + OOKLA_PROGRESS, 10001);
  ok &= check(!parse_ookla(PayloadView(oo, sizeof(oo)), o), "ookla progress");
  printf("speed_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
