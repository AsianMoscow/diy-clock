#include "core/binary_source.h"

#ifdef ARDUINO
#include "config.h"

namespace binproto {

TransportStatus HttpFrameSource::begin(const char* path, uint32_t timeout_ms) {
  return transport_.begin(SERVER_HOST, SERVER_PORT, path, timeout_ms);
}

TransportStatus HttpFrameSource::next(FrameInfo& out) {
  return transport_.next(out);
}

void HttpFrameSource::close() {
  transport_.close();
}

int HttpFrameSource::httpStatus() const {
  return transport_.http_status();
}

uint32_t HttpFrameSource::contentLength() const {
  return transport_.content_length();
}

HttpFrameSource& httpSource() {
  static HttpFrameSource source;
  return source;
}

}  // namespace binproto

#endif
