#include "core/result_data.h"

namespace binproto {

static bool parse_code_detail(const PayloadView& view, ResultPayload& out) {
  if (view.size() != RESULT_PAYLOAD_SIZE) return false;
  ResultPayload p;
  if (!view.u16(RESULT_CODE, p.code) || !view.u16(RESULT_DETAIL, p.detail)) return false;
  out = p;
  return true;
}

bool parse_result(const PayloadView& view, ResultPayload& out) {
  return parse_code_detail(view, out);
}

bool parse_error(const PayloadView& view, ResultPayload& out) {
  return parse_code_detail(view, out);
}

}  // namespace binproto
