// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "core/blob_data.h"

namespace binproto {

bool parse_quote_meta(const PayloadView& view, QuoteMetaPayload& out) {
  if (view.size() < QUOTE_META_BASE_SIZE) return false;
  uint8_t author_len = 0;
  if (!view.u8(QUOTE_AUTHOR_LEN, author_len)) return false;
  if (author_len > 79) return false;
  if (view.size() != (size_t)QUOTE_META_BASE_SIZE + author_len) return false;
  QuoteMetaPayload p;
  if (!view.u32(QUOTE_COUNT, p.count) ||
      !view.u32(QUOTE_INDEX, p.index) ||
      !view.u16(QUOTE_TEXT_LEN, p.text_len)) return false;
  p.author_len = author_len;
  p.author = reinterpret_cast<const char*>(view.data() + QUOTE_AUTHOR);
  out = p;
  return true;
}

bool parse_blob_chunk(const PayloadView& view, BlobChunkPayload& out) {
  if (view.size() < BLOB_CHUNK_HEAD_SIZE) return false;
  BlobChunkPayload p;
  if (!view.u16(BLOB_OFFSET, p.offset) ||
      !view.u16(BLOB_TOTAL, p.total) ||
      !view.u16(BLOB_LENGTH, p.length)) return false;
  if (p.length > BLOB_CHUNK_MAX) return false;
  if (view.size() != (size_t)BLOB_CHUNK_HEAD_SIZE + p.length) return false;
  if ((uint32_t)p.offset + p.length > p.total) return false;
  p.data = view.data() + BLOB_CHUNK_HEAD_SIZE;
  out = p;
  return true;
}

}  // namespace binproto
