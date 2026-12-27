#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

// Чистый разбор кадров RESULT и ERROR (payload 4 байта: код и подробность).
namespace binproto {

constexpr size_t RESULT_CODE = 0;
constexpr size_t RESULT_DETAIL = 2;
constexpr size_t RESULT_PAYLOAD_SIZE = 4;

struct ResultPayload {
  uint16_t code = 0;
  uint16_t detail = 0;
};

bool parse_result(const PayloadView& view, ResultPayload& out);
bool parse_error(const PayloadView& view, ResultPayload& out);

}  // namespace binproto
