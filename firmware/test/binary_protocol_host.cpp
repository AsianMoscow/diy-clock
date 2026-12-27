#include "core/binary_protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

using namespace binproto;

static void test_reference_vector() {
  // Точный эталон из server/test_clock_protocol.py:
  // pack_value(ERROR, 1, 2, seq=3, revision=0x11223344, last=True)
  const uint8_t expected[] = {
      0x44, 0x43, 0x4c, 0x4b, 0x01, 0x01, 0x01, 0x00, 0x03, 0x00,
      0x44, 0x33, 0x22, 0x11, 0x04, 0x00, 0x55, 0x55, 0x28, 0xc2,
      0x01, 0x00, 0x02, 0x00};
  const uint8_t payload[] = {0x01, 0x00, 0x02, 0x00};
  uint8_t out[32];
  FrameStatus st = PROTO_OK;
  size_t n = build_frame(out, sizeof(out), FT_ERROR, payload, sizeof(payload),
                         3, 0x11223344u, true, &st);
  assert(st == PROTO_OK);
  assert(n == sizeof(expected));
  assert(memcmp(out, expected, sizeof(expected)) == 0);

  FrameInfo frame;
  assert(parse_frame(expected, sizeof(expected), frame) == PROTO_OK);
  assert(frame.header.type == FT_ERROR);
  assert(frame.header.seq == 3);
  assert(frame.header.revision == 0x11223344u);
  assert(frame.last());
  assert(frame.header.payload_len == 4);
  assert(frame.size == sizeof(expected));
  assert(read_u16(frame.payload) == EC_BAD_REQUEST);
  assert(read_u16(frame.payload + 2) == 2);

  // CRC потока совпадает с zlib.crc32(header[:16] + payload).
  assert(crc32_ieee(expected, 16) == 0xc6e7b650u);
  uint32_t chain = crc32_ieee(expected, 16);
  chain = crc32_ieee(expected + 20, 4, chain);
  assert(chain == 0xc2285555u);
}

static void test_corruption_and_limits() {
  uint8_t payload[16];
  for (size_t i = 0; i < sizeof(payload); ++i) payload[i] = (uint8_t)i;
  uint8_t data[MAX_FRAME_SIZE];
  size_t n = build_frame(data, sizeof(data), FT_CLOCK, payload, sizeof(payload),
                         0, 7, false);
  assert(n == HEADER_SIZE + sizeof(payload));
  FrameInfo frame;
  for (size_t i = 0; i < n; ++i) {
    uint8_t copy[64];
    memcpy(copy, data, n);
    copy[i] ^= 1;
    assert(parse_frame(copy, n, frame) != PROTO_OK);
  }
  assert(parse_frame(data, n - 1, frame) != PROTO_OK);
  uint8_t extra[64];
  memcpy(extra, data, n);
  extra[n] = 0;
  assert(parse_frame(extra, n + 1, frame) == PROTO_EXTRA_BYTES);

  // Неизвестные флаги, версия, тип, длина и размер.
  uint8_t bad[64];
  memcpy(bad, data, n);
  write_u16(bad + 6, 0x0002);
  assert(parse_header(bad, n, frame.header) == PROTO_BAD_FLAGS);
  memcpy(bad, data, n);
  bad[4] = 2;
  assert(parse_header(bad, n, frame.header) == PROTO_BAD_VERSION);
  memcpy(bad, data, n);
  bad[5] = 0x7f;
  assert(parse_header(bad, n, frame.header) == PROTO_UNKNOWN_TYPE);
  memcpy(bad, data, n);
  write_u16(bad + 14, MAX_PAYLOAD + 1);
  assert(parse_header(bad, n, frame.header) == PROTO_TOO_LARGE);
  assert(parse_header(bad, 19, frame.header) == PROTO_SHORT_HEADER);

  // Граница payload 480/481.
  uint8_t big[MAX_PAYLOAD];
  memset(big, 0xA5, sizeof(big));
  uint8_t frame_buf[MAX_FRAME_SIZE];
  assert(build_frame(frame_buf, sizeof(frame_buf), FT_BLOB_CHUNK, big,
                     MAX_PAYLOAD, 0, 0, true, nullptr) == MAX_FRAME_SIZE);
  assert(parse_frame(frame_buf, MAX_FRAME_SIZE, frame) == PROTO_OK);
  FrameStatus st = PROTO_OK;
  assert(build_frame(frame_buf, sizeof(frame_buf), FT_BLOB_CHUNK, big,
                     MAX_PAYLOAD + 1, 0, 0, true, &st) == 0);
  assert(st == PROTO_TOO_LARGE);
  st = PROTO_OK;
  assert(build_frame(frame_buf, 10, FT_BLOB_CHUNK, big, 1, 0, 0, true, &st) == 0);
  assert(st == PROTO_BUFFER_TOO_SMALL);
}

static FrameInfo make_frame(uint8_t* buf, uint16_t seq, uint32_t revision,
                            bool last) {
  uint8_t payload[2] = {1, 2};
  size_t n = build_frame(buf, 64, FT_HISTORY_POINTS, payload, sizeof(payload),
                         seq, revision, last);
  assert(n > 0);
  FrameInfo info;
  assert(parse_frame(buf, n, info) == PROTO_OK);
  return info;
}

static void test_stream_validator() {
  uint8_t a[64], b[64], c[64];
  FrameInfo f0 = make_frame(a, 0, 55, false);
  FrameInfo f1 = make_frame(b, 1, 55, true);
  FrameInfo bad_seq = make_frame(c, 3, 55, true);
  StreamValidator v;
  assert(v.finish() == PROTO_MISSING_LAST);
  assert(v.accept(f0) == PROTO_OK);
  assert(v.accept(f1) == PROTO_OK);
  assert(v.finish() == PROTO_OK);
  assert(v.accept(f1) == PROTO_AFTER_LAST);

  v.reset();
  assert(v.accept(bad_seq) == PROTO_BAD_SEQUENCE);
  v.reset();
  FrameInfo other_rev = make_frame(c, 1, 56, true);
  assert(v.accept(f0) == PROTO_OK);
  assert(v.accept(other_rev) == PROTO_BAD_REVISION);
  assert(v.finish() == PROTO_MISSING_LAST);

  v.reset();
  FrameInfo mid_last = make_frame(b, 1, 55, false);
  assert(v.accept(f0) == PROTO_OK);
  assert(v.accept(mid_last) == PROTO_OK);
  assert(v.finish() == PROTO_MISSING_LAST);
  (void)c;
}

static void test_payload_view() {
  uint8_t payload[CLOCK_PAYLOAD_SIZE];
  memset(payload, 0, sizeof(payload));
  write_u32(payload + CLOCK_TS, 0x12345678u);
  write_u16(payload + CLOCK_WEATHER_RISE, NO_TIME_U16);
  payload[CLOCK_WEATHER_ICON] = 5;
  memcpy(payload + CLOCK_WEATHER_DESC, "Ясно", 9);  // Ясно + NUL

  PayloadView v(payload, sizeof(payload));
  uint32_t ts = 0;
  uint16_t rise = 0;
  uint8_t icon = 0;
  const char* desc = nullptr;
  assert(v.u32(CLOCK_TS, ts) && ts == 0x12345678u);
  assert(v.u16(CLOCK_WEATHER_RISE, rise) && rise == NO_TIME_U16);
  assert(v.u8(CLOCK_WEATHER_ICON, icon) && icon == 5);
  assert(v.cstring(CLOCK_WEATHER_DESC, 48, desc));
  assert(strcmp(desc, "Ясно") == 0);
  assert(!v.u32(sizeof(payload) - 2, ts));
  assert(!v.cstring(CLOCK_WEATHER_DESC, 4, desc));  // нет NUL в поле
}

int main() {
  test_reference_vector();
  test_corruption_and_limits();
  test_stream_validator();
  test_payload_view();
  printf("binary_protocol host tests: OK\n");
  return 0;
}
