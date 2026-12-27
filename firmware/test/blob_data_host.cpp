#include <stdio.h>
#include <string.h>
#include "core/blob_data.h"

using namespace binproto;

static bool check(bool ok, const char* name) {
  if (!ok) printf("FAIL: %s\n", name);
  return ok;
}

int main() {
  bool ok = true;
  uint8_t meta[12 + 4] = {0};
  write_u32(meta + QUOTE_COUNT, 7);
  write_u32(meta + QUOTE_INDEX, 3);
  write_u16(meta + QUOTE_TEXT_LEN, 20);
  meta[QUOTE_AUTHOR_LEN] = 4;
  memcpy(meta + QUOTE_AUTHOR, "Тест", 4);
  QuoteMetaPayload qm;
  ok &= check(parse_quote_meta(PayloadView(meta, sizeof(meta)), qm), "meta parse");
  ok &= check(qm.count == 7 && qm.index == 3 && qm.text_len == 20, "meta values");
  ok &= check(qm.author_len == 4 && memcmp(qm.author, "Тест", 4) == 0, "meta author");
  ok &= check(!parse_quote_meta(PayloadView(meta, sizeof(meta) - 1), qm), "meta short");
  meta[QUOTE_AUTHOR_LEN] = 80;
  ok &= check(!parse_quote_meta(PayloadView(meta, sizeof(meta) + 76), qm), "meta author max");

  uint8_t chunk[6 + 5] = {0};
  write_u16(chunk + BLOB_OFFSET, 2);
  write_u16(chunk + BLOB_TOTAL, 7);
  write_u16(chunk + BLOB_LENGTH, 5);
  memcpy(chunk + 6, "мир  ", 5);
  BlobChunkPayload bc;
  ok &= check(parse_blob_chunk(PayloadView(chunk, sizeof(chunk)), bc), "blob parse");
  ok &= check(bc.offset == 2 && bc.total == 7 && bc.length == 5, "blob values");
  ok &= check(memcmp(bc.data, "мир  ", 5) == 0, "blob data");
  ok &= check(!parse_blob_chunk(PayloadView(chunk, sizeof(chunk) - 1), bc), "blob short");
  uint8_t bad[6] = {0};
  write_u16(bad + BLOB_OFFSET, 5);
  write_u16(bad + BLOB_TOTAL, 5);
  write_u16(bad + BLOB_LENGTH, 1);
  ok &= check(!parse_blob_chunk(PayloadView(bad, 6), bc), "blob bounds");
  write_u16(bad + BLOB_OFFSET, 0);
  write_u16(bad + BLOB_TOTAL, 0);
  write_u16(bad + BLOB_LENGTH, 0);
  ok &= check(parse_blob_chunk(PayloadView(bad, 6), bc), "blob empty");
  printf("blob_data host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
