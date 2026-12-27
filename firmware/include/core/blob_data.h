// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Разбор кадров QUOTE_META и BLOB_CHUNK без Arduino (протокол /api/v2).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

namespace binproto {

struct QuoteMetaPayload {
  uint32_t count = 0;
  uint32_t index = 0;
  uint16_t text_len = 0;
  uint8_t author_len = 0;
  const char* author = nullptr;
};

struct BlobChunkPayload {
  uint16_t offset = 0;
  uint16_t total = 0;
  uint16_t length = 0;
  const uint8_t* data = nullptr;
};

bool parse_quote_meta(const PayloadView& view, QuoteMetaPayload& out);
bool parse_blob_chunk(const PayloadView& view, BlobChunkPayload& out);

}  // namespace binproto
