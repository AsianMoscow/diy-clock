// SPDX-License-Identifier: GPL-3.0-only
#include "core/binary_transport.h"

#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include "build_info.h"
#include "core/diagnostics.h"
#endif

namespace binproto {

static bool eq_ci(const char* a, const char* b) {
  while (*a && *b) {
    char ca = *a;
    char cb = *b;
    if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
    if (ca != cb) return false;
    ++a;
    ++b;
  }
  return *a == 0 && *b == 0;
}

const char* transport_status_name(TransportStatus status) {
  switch (status) {
    case TS_OK: return "ok";
    case TS_NEED_MORE: return "need-more";
    case TS_END: return "end";
    case TS_BUSY: return "busy";
    case TS_ARGUMENT: return "argument";
    case TS_NETWORK: return "network";
    case TS_TIMEOUT: return "timeout";
    case TS_HTTP_STATUS: return "http-status";
    case TS_HEAD_BAD: return "head-bad";
    case TS_HEAD_TOO_LARGE: return "head-too-large";
    case TS_CONTENT_TYPE: return "content-type";
    case TS_CONTENT_LENGTH: return "content-length";
    case TS_CHUNKED: return "chunked";
    case TS_FRAME: return "frame";
    case TS_STREAM: return "stream";
    case TS_BODY_SHORT: return "body-short";
    case TS_BODY_LONG: return "body-long";
  }
  return "unknown";
}

HttpHeadParser::HttpHeadParser() {
  reset();
}

void HttpHeadParser::reset() {
  line_[0] = 0;
  line_len_ = 0;
  total_ = 0;
  status_code_ = 0;
  content_length_ = 0;
  first_line_ = true;
  status_seen_ = false;
  content_type_seen_ = false;
  content_length_seen_ = false;
  complete_ = false;
}

TransportStatus HttpHeadParser::feed(uint8_t byte) {
  if (complete_) return TS_OK;
  if (total_ >= HTTP_HEAD_TOTAL_MAX) return TS_HEAD_TOO_LARGE;
  ++total_;
  char c = (char)byte;
  if (c == '\n') {
    if (line_len_ > 0 && line_[line_len_ - 1] == '\r') {
      line_[--line_len_] = 0;
    } else {
      return TS_HEAD_BAD;
    }
    TransportStatus st = finish_line();
    if (st != TS_OK) return st;
    if (!complete_) {
      line_len_ = 0;
      line_[0] = 0;
    }
    return TS_OK;
  }
  if (line_len_ + 1 >= HTTP_HEAD_LINE_MAX) return TS_HEAD_TOO_LARGE;
  line_[line_len_++] = c;
  line_[line_len_] = 0;
  return TS_OK;
}

TransportStatus HttpHeadParser::finish_line() {
  if (line_len_ == 0) {
    if (first_line_) return TS_HEAD_BAD;
    if (!status_seen_) return TS_HEAD_BAD;
    if (!content_type_seen_) return TS_CONTENT_TYPE;
    if (!content_length_seen_) return TS_CONTENT_LENGTH;
    complete_ = true;
    return TS_OK;
  }
  if (first_line_) {
    if (strncmp(line_, "HTTP/", 5) != 0) return TS_HEAD_BAD;
    const char* sp = strchr(line_, ' ');
    if (!sp) return TS_HEAD_BAD;
    while (*sp == ' ') ++sp;
    if (sp[0] < '0' || sp[0] > '9' ||
        sp[1] < '0' || sp[1] > '9' ||
        sp[2] < '0' || sp[2] > '9') {
      return TS_HEAD_BAD;
    }
    int code = (sp[0] - '0') * 100 + (sp[1] - '0') * 10 + (sp[2] - '0');
    if (code < 100 || code > 599) return TS_HTTP_STATUS;
    status_code_ = code;
    status_seen_ = true;
    first_line_ = false;
    return TS_OK;
  }
  char* colon = strchr(line_, ':');
  if (!colon || colon == line_) return TS_HEAD_BAD;
  *colon = 0;
  char* val = colon + 1;
  while (*val == ' ' || *val == '\t') ++val;
  size_t len = strlen(val);
  while (len > 0 && (val[len - 1] == ' ' || val[len - 1] == '\t')) {
    val[--len] = 0;
  }
  if (eq_ci(line_, "Content-Type")) {
    if (content_type_seen_) return TS_HEAD_BAD;
    if (strcmp(val, "application/vnd.diyclock.binary") != 0) return TS_CONTENT_TYPE;
    content_type_seen_ = true;
    return TS_OK;
  }
  if (eq_ci(line_, "Content-Length")) {
    if (content_length_seen_ || *val == 0) return TS_CONTENT_LENGTH;
    uint64_t value = 0;
    for (const char* p = val; *p; ++p) {
      if (*p < '0' || *p > '9') return TS_CONTENT_LENGTH;
      value = value * 10 + (uint64_t)(*p - '0');
      if (value > HTTP_MAX_RESPONSE_BYTES) return TS_CONTENT_LENGTH;
    }
    content_length_ = (uint32_t)value;
    content_length_seen_ = true;
    return TS_OK;
  }
  if (eq_ci(line_, "Transfer-Encoding")) {
    return TS_CHUNKED;
  }
  return TS_OK;
}

TransportStatus read_exact(BinaryByteStream& stream, uint8_t* dst,
                           size_t len, uint32_t timeout_ms) {
  if ((!dst && len > 0) || !dst) return TS_ARGUMENT;
  uint32_t started = stream.millis();
  size_t got = 0;
  while (got < len) {
    int value = stream.read();
    if (value >= 0) {
      dst[got++] = (uint8_t)value;
      continue;
    }
    if (!stream.connected()) return TS_NETWORK;
    if ((uint32_t)(stream.millis() - started) >= timeout_ms) return TS_TIMEOUT;
    stream.delayMs(2);
  }
  return TS_OK;
}

TransportStatus read_http_head(BinaryByteStream& stream, HttpHeadParser& head,
                               uint32_t timeout_ms) {
  head.reset();
  uint32_t started = stream.millis();
  while (!head.complete()) {
    int value = stream.read();
    if (value >= 0) {
      TransportStatus st = head.feed((uint8_t)value);
      if (st != TS_OK) return st;
      continue;
    }
    if (!stream.connected()) return TS_NETWORK;
    if ((uint32_t)(stream.millis() - started) >= timeout_ms) return TS_TIMEOUT;
    stream.delayMs(2);
  }
  return TS_OK;
}

StreamFrameReader::StreamFrameReader()
    : stream_(nullptr), content_length_(0), remaining_(0), timeout_ms_(0),
      frames_(0), bytes_read_(0) {
  validator_.reset();
}

void StreamFrameReader::reset(BinaryByteStream* stream, uint32_t content_length,
                              uint32_t timeout_ms) {
  stream_ = stream;
  content_length_ = content_length;
  remaining_ = content_length;
  timeout_ms_ = timeout_ms;
  frames_ = 0;
  bytes_read_ = 0;
  validator_.reset();
}

TransportStatus StreamFrameReader::accept_frame(const FrameInfo& frame) {
  FrameStatus st = validator_.accept(frame);
  if (st != PROTO_OK) return TS_STREAM;
  return TS_OK;
}

TransportStatus StreamFrameReader::next(FrameInfo& out) {
  if (!stream_) return TS_ARGUMENT;
  if (validator_.finished()) {
    return remaining_ == 0 ? TS_END : TS_BODY_LONG;
  }
  if (remaining_ == 0) {
    FrameStatus st = validator_.finish();
    return st == PROTO_OK ? TS_END : TS_STREAM;
  }
  if (remaining_ < HEADER_SIZE) return TS_BODY_SHORT;

  TransportStatus st = read_exact(*stream_, frame_, HEADER_SIZE, timeout_ms_);
  if (st == TS_NETWORK) return TS_BODY_SHORT;
  if (st != TS_OK) return st;

  Header header;
  FrameStatus fs = parse_header(frame_, HEADER_SIZE, header);
  if (fs != PROTO_OK) return TS_FRAME;
  size_t total = (size_t)HEADER_SIZE + header.payload_len;
  if (total > remaining_) return TS_BODY_SHORT;
  if (header.payload_len > 0) {
    st = read_exact(*stream_, frame_ + HEADER_SIZE, header.payload_len, timeout_ms_);
    if (st == TS_NETWORK) return TS_BODY_SHORT;
    if (st != TS_OK) return st;
  }

  FrameInfo frame;
  fs = parse_frame(frame_, total, frame);
  if (fs != PROTO_OK) return TS_FRAME;
  st = accept_frame(frame);
  if (st != TS_OK) return st;
  remaining_ -= (uint32_t)total;
  ++frames_;
  bytes_read_ += (uint32_t)total;
  if (frame.last() && remaining_ != 0) return TS_BODY_LONG;
  out = frame;
  return TS_OK;
}

#ifdef ARDUINO

WiFiByteStream::WiFiByteStream() : client_(nullptr) {}

WiFiByteStream::~WiFiByteStream() {
  stop();
  delete reinterpret_cast<WiFiClient*>(client_);
  client_ = nullptr;
}

bool WiFiByteStream::connect(const char* host, uint16_t port, uint32_t timeout_ms) {
  stop();
  if (!host || !*host) return false;
  // Один WiFiClient на все запросы: без new/delete на каждый запрос меньше
  // фрагментации heap.
  if (!client_) {
    client_ = new WiFiClient();
    if (!client_) return false;
  }
  WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
  client->setTimeout(timeout_ms);
  if (!client->connect(host, port)) {
    stop();
    return false;
  }
  return true;
}

bool WiFiByteStream::write_all(const uint8_t* data, size_t len, uint32_t timeout_ms) {
  WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
  if (!client || (!data && len > 0)) return false;
  uint32_t started = ::millis();
  size_t written = 0;
  while (written < len) {
    size_t n = client->write(data + written, len - written);
    if (n > 0) {
      written += n;
      continue;
    }
    if (!client->connected() && client->available() == 0) return false;
    if ((uint32_t)(::millis() - started) >= timeout_ms) return false;
    ::delay(2);
  }
  return true;
}

void WiFiByteStream::stop() {
  if (client_) {
    WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
    client->stop();
  }
}

int WiFiByteStream::available() {
  WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
  return client ? client->available() : 0;
}

int WiFiByteStream::read() {
  WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
  if (!client) return -1;
  int value = client->read();
  return value >= 0 ? value : -1;
}

bool WiFiByteStream::connected() {
  WiFiClient* client = reinterpret_cast<WiFiClient*>(client_);
  return client && (client->connected() || client->available() > 0);
}

uint32_t WiFiByteStream::millis() {
  return ::millis();
}

void WiFiByteStream::delayMs(uint32_t ms) {
  if (ms > 0) ::delay(ms);
}

BinaryTransport* BinaryTransport::current_ = nullptr;

BinaryTransport::BinaryTransport() : active_(false), diag_closed_(true), heap_before_(0), block_before_(0) {}

BinaryTransport::~BinaryTransport() {
  close();
}

TransportStatus BinaryTransport::begin(const char* host, uint16_t port,
                                       const char* path, uint32_t timeout_ms) {
  return begin_impl(host, port, path, false, nullptr, 0, nullptr, timeout_ms);
}

TransportStatus BinaryTransport::begin_post(const char* host, uint16_t port,
                                            const char* path, const uint8_t* body,
                                            size_t body_len, const char* token,
                                            uint32_t timeout_ms) {
  if (body_len > MAX_FRAME_SIZE || (body_len > 0 && !body)) return TS_ARGUMENT;
  return begin_impl(host, port, path, true, body, body_len, token, timeout_ms);
}

TransportStatus BinaryTransport::begin_impl(const char* host, uint16_t port,
                                            const char* path, bool post,
                                            const uint8_t* body, size_t body_len,
                                            const char* token, uint32_t timeout_ms) {
  if (!host || !*host || !path || !*path || port == 0) return TS_ARGUMENT;
  if (active_ || (current_ && current_ != this)) return TS_BUSY;
  if (current_ == this) current_ = nullptr;

  current_ = this;
  heap_before_ = ESP.getFreeHeap();
  block_before_ = ESP.getMaxFreeBlockSize();
  DiagScope scope("FW-03", "bin-request");
  if (!stream_.connect(host, port, timeout_ms)) {
    if (current_ == this) current_ = nullptr;
    return TS_NETWORK;
  }
  char request[384];
  char token_line[96] = "";
  int length;
  if (post) {
    if (token && *token) {
      int n = snprintf(token_line, sizeof(token_line), "X-Token: %s\r\n", token);
      if (n <= 0 || (size_t)n >= sizeof(token_line)) {
        stream_.stop();
        if (current_ == this) current_ = nullptr;
        return TS_ARGUMENT;
      }
    }
    length = snprintf(request, sizeof(request),
                      "POST %s HTTP/1.0\r\n"
                      "Host: %s:%u\r\n"
                      "User-Agent: DIYClock/%s\r\n"
                      "Accept: application/vnd.diyclock.binary\r\n"
                      "Content-Type: application/vnd.diyclock.binary\r\n"
                      "Content-Length: %u\r\n"
                      "%sConnection: close\r\n\r\n",
                      path, host, (unsigned)port, FW_FULL, (unsigned)body_len, token_line);
  } else {
    length = snprintf(request, sizeof(request),
                      "GET %s HTTP/1.0\r\n"
                      "Host: %s:%u\r\n"
                      "User-Agent: DIYClock/%s\r\n"
                      "Accept: application/vnd.diyclock.binary\r\n"
                      "Connection: close\r\n\r\n",
                      path, host, (unsigned)port, FW_FULL);
  }
  if (length <= 0 || (size_t)length >= sizeof(request)) {
    stream_.stop();
    if (current_ == this) current_ = nullptr;
    return TS_ARGUMENT;
  }
  if (!stream_.write_all((const uint8_t*)request, (size_t)length, timeout_ms)) {
    stream_.stop();
    if (current_ == this) current_ = nullptr;
    return TS_NETWORK;
  }
  if (body_len > 0 &&
      !stream_.write_all(body, body_len, timeout_ms)) {
    stream_.stop();
    if (current_ == this) current_ = nullptr;
    return TS_NETWORK;
  }
  TransportStatus st = read_http_head(stream_, head_, timeout_ms);
  if (st != TS_OK) {
    stream_.stop();
    if (current_ == this) current_ = nullptr;
    return st;
  }
  diagPoint("FW-03", "bin-head");
  reader_.reset(&stream_, head_.content_length(), timeout_ms);
  active_ = true;
  diag_closed_ = false;
  if (head_.status_code() != 200) return TS_HTTP_STATUS;
  return TS_OK;
}

TransportStatus BinaryTransport::next(FrameInfo& out) {
  if (!active_) return TS_ARGUMENT;
  TransportStatus st = reader_.next(out);
  if (st != TS_OK) {
    if (!diag_closed_) {
      diagStream("FW-03", "bin-done", reader_.frames_read(), reader_.bytes_read(), heap_before_, block_before_);
      diag_closed_ = true;
    }
    stream_.stop();
    active_ = false;
    if (current_ == this) current_ = nullptr;
  }
  return st;
}

void BinaryTransport::close() {
  if (active_ || !diag_closed_) {
    if (!diag_closed_) {
      diagStream("FW-03", "bin-done", reader_.frames_read(), reader_.bytes_read(), heap_before_, block_before_);
      diag_closed_ = true;
    }
    stream_.stop();
  }
  active_ = false;
  if (current_ == this) current_ = nullptr;
}

#endif

}  // namespace binproto
