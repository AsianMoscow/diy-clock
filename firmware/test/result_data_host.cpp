#include <stdio.h>
#include "core/result_data.h"
using namespace binproto;
static bool check(bool ok, const char* name) { if (!ok) printf("FAIL: %s\n", name); return ok; }
int main() {
  bool ok = true;
  uint8_t b[4] = {0};
  write_u16(b + RESULT_CODE, 4);
  write_u16(b + RESULT_DETAIL, 7);
  ResultPayload r;
  ok &= check(parse_result(PayloadView(b, sizeof(b)), r), "result parse");
  ok &= check(r.code == 4 && r.detail == 7, "result values");
  ResultPayload e;
  ok &= check(parse_error(PayloadView(b, sizeof(b)), e), "error parse");
  ok &= check(e.code == 4 && e.detail == 7, "error values");
  ok &= check(!parse_result(PayloadView(b, sizeof(b) - 1), r), "result short");
  ok &= check(!parse_error(PayloadView(b, sizeof(b) + 1), e), "error long");
  printf("result_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
