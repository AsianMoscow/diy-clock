// SPDX-License-Identifier: GPL-3.0-only
// Host-проверки HTTP- и потокового слоя бинарного транспорта (без Arduino).
#include "core/binary_transport.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

using namespace binproto;

class FakeStream : public BinaryByteStream {
 public:
  std::vector<uint8_t> data;
  size_t pos = 0;
  bool open = true;
  bool send_eof = true;
  uint32_t now = 0;
  uint32_t step = 5;

  int available() override { return (int)(data.size() - pos); }
  int read() override {
    if (pos < data.size()) return data[pos++];
    return -1;
  }
  bool connected() override { return open || pos < data.size(); }
  uint32_t millis() override { return now; }
  void delayMs(uint32_t ms) override { now += ms ? ms : step; }
};

static std::string head(const char* status = "200 OK",
                        const char* ct = "application/vnd.diyclock.binary",
                        int length = -1,
                        const char* extra = "") {
  char buf[512];
  if (length >= 0) {
    snprintf(buf, sizeof(buf),
             "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n%s\r\n",
             status, ct, length, extra);
  } else {
    snprintf(buf, sizeof(buf), "HTTP/1.1 %s\r\nContent-Type: %s\r\n%s\r\n",
             status, ct, extra);
  }
  return std::string(buf);
}

static bool expect(bool ok, const char* what) {
  if (!ok) fprintf(stderr, "FAIL: %s\n", what);
  return ok;
}

static bool parse_head_only(const std::string& text, TransportStatus want,
                            int want_status, uint32_t want_len,
                            TransportStatus want_head = TS_OK) {
  FakeStream s;
  s.data.assign(text.begin(), text.end());
  HttpHeadParser h;
  TransportStatus st = read_http_head(s, h, 100);
  if (!expect(st == want && h.status_code() == want_status &&
              h.content_length() == want_len, "HTTP head")) {
    fprintf(stderr, "  got %s status=%d len=%u\n", transport_status_name(st),
            h.status_code(), (unsigned)h.content_length());
    return false;
  }
  (void)want_head;
  return true;
}

int main() {
  bool ok = true;
  uint8_t frame[2][MAX_FRAME_SIZE];
  size_t frame_len[2];
  const uint8_t p1[4] = {1, 2, 3, 4};
  const uint8_t p2[2] = {9, 8};
  frame_len[0] = build_frame(frame[0], sizeof(frame[0]), FT_RESULT, p1,
                             sizeof(p1), 0, 77, false);
  frame_len[1] = build_frame(frame[1], sizeof(frame[1]), FT_STATUS, p2,
                             sizeof(p2), 1, 77, true);
  ok &= expect(frame_len[0] > 0 && frame_len[1] > 0, "build frames");
  std::string body;
  body.append((const char*)frame[0], frame_len[0]);
  body.append((const char*)frame[1], frame_len[1]);

  // HTTP head parser
  ok &= parse_head_only(head("200 OK", "application/vnd.diyclock.binary",
                             (int)body.size()),
                        TS_OK, 200, (uint32_t)body.size());
  ok &= parse_head_only(head("403 Forbidden", "application/vnd.diyclock.binary", 24),
                        TS_OK, 403, 24);
  ok &= parse_head_only(head("200 OK", "text/plain", 10), TS_CONTENT_TYPE, 200, 0);
  ok &= parse_head_only(head("200 OK", "application/vnd.diyclock.binary", -1),
                        TS_CONTENT_LENGTH, 200, 0);
  ok &= parse_head_only(head("200 OK", "application/vnd.diyclock.binary", 10,
                             "Transfer-Encoding: chunked\r\n"),
                        TS_CHUNKED, 200, 10);
  ok &= parse_head_only(head("200 OK", "application/vnd.diyclock.binary", 10,
                             "Content-Length: 10\r\n"),
                        TS_CONTENT_LENGTH, 200, 10);
  ok &= parse_head_only("HTTP/1.1 200 OK\r\nContent-Type: application/vnd.diyclock.binary\r\n"
                        "Content-Length: 1048577\r\n\r\n",
                        TS_CONTENT_LENGTH, 200, 0);
  ok &= parse_head_only("HTTP/1.1 200 OK\r\nContent-Type: application/vnd.diyclock.binary\r\n"
                        "Content-Length: 10\r\n\r\n",
                        TS_OK, 200, 10);
  ok &= parse_head_only("BAD LINE\r\n\r\n", TS_HEAD_BAD, 0, 0);
  {
    std::string huge = "HTTP/1.1 200 OK\r\nX-Long: ";
    huge += std::string(120, 'a');
    ok &= parse_head_only(huge, TS_HEAD_TOO_LARGE, 200, 0);
  }
  {
    std::string big = "HTTP/1.1 200 OK\r\n";
    for (int i = 0; i < 6; ++i) {
      big += "X-Pad: " + std::string(70, 'a') + "\r\n";
    }
    big += "\r\n";
    FakeStream s;
    s.data.assign(big.begin(), big.end());
    HttpHeadParser h;
    TransportStatus st = read_http_head(s, h, 100);
    ok &= expect(st == TS_HEAD_TOO_LARGE, "HTTP head total limit");
  }

  // Full stream reader
  {
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary",
                           (int)body.size()) + body;
    s.data.assign(all.begin(), all.end());
    HttpHeadParser h;
    TransportStatus st = read_http_head(s, h, 100);
    ok &= expect(st == TS_OK && h.status_code() == 200 &&
                 h.content_length() == body.size(), "stream head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    st = r.next(fi);
    ok &= expect(st == TS_OK && fi.header.type == FT_RESULT &&
                 fi.header.seq == 0 && !fi.last() && fi.header.revision == 77,
                 "first frame");
    st = r.next(fi);
    ok &= expect(st == TS_OK && fi.header.type == FT_STATUS &&
                 fi.header.seq == 1 && fi.last() && fi.header.payload_len == 2,
                 "last frame");
    st = r.next(fi);
    ok &= expect(st == TS_END && r.frames_read() == 2 &&
                 r.bytes_read() == body.size(), "stream end");
  }

  // Truncated body and extra bytes
  {
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary",
                           (int)body.size() - 3) + body.substr(0, body.size() - 3);
    s.data.assign(all.begin(), all.end());
    s.open = false;
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "trunc head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_OK, "short first");
    ok &= expect(r.next(fi) == TS_BODY_SHORT, "body short");
  }
  {
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary",
                           (int)body.size() + 1) + body + "X";
    s.data.assign(all.begin(), all.end());
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "long head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_OK, "long first");
    ok &= expect(r.next(fi) == TS_BODY_LONG, "body long");
  }

  // Corrupted CRC, sequence, revision, missing LAST
  {
    FakeStream s;
    std::string broken = body;
    broken[broken.size() - 1] ^= 0x40;
    std::string all = head("200 OK", "application/vnd.diyclock.binary",
                           (int)broken.size()) + broken;
    s.data.assign(all.begin(), all.end());
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "crc head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_OK, "crc first");
    ok &= expect(r.next(fi) == TS_FRAME, "crc frame");
  }
  {
    uint8_t one[MAX_FRAME_SIZE];
    size_t n = build_frame(one, sizeof(one), FT_RESULT, p1, sizeof(p1), 1, 5, true);
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary", (int)n) +
                      std::string((const char*)one, n);
    s.data.assign(all.begin(), all.end());
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "seq head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_STREAM, "seq mismatch");
  }
  {
    uint8_t one[MAX_FRAME_SIZE];
    size_t n = build_frame(one, sizeof(one), FT_RESULT, p1, sizeof(p1), 0, 5, false);
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary", (int)n) +
                      std::string((const char*)one, n);
    s.data.assign(all.begin(), all.end());
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "no last head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 100);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_OK, "no last frame");
    ok &= expect(r.next(fi) == TS_STREAM, "missing LAST");
  }

  // Timeout without connection close
  {
    FakeStream s;
    std::string all = head("200 OK", "application/vnd.diyclock.binary", 50) +
                      std::string((const char*)frame[0], 10);
    s.data.assign(all.begin(), all.end());
    s.open = true;
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 100) == TS_OK, "timeout head");
    StreamFrameReader r;
    r.reset(&s, h.content_length(), 25);
    FrameInfo fi;
    ok &= expect(r.next(fi) == TS_TIMEOUT, "timeout frame");
  }
  {
    FakeStream s;
    std::string partial = "HTTP/1.1 200 OK\r\nContent-Type: application/";
    s.data.assign(partial.begin(), partial.end());
    s.open = true;
    HttpHeadParser h;
    ok &= expect(read_http_head(s, h, 5) == TS_TIMEOUT, "head timeout");
  }

  printf("binary_transport host tests: %s\n", ok ? "OK" : "FAILED");
  return ok ? 0 : 1;
}
