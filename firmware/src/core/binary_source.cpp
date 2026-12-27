#include "core/binary_source.h"

#ifdef ARDUINO
#include "config.h"

namespace binproto {

void HttpFrameSource::setPost(const uint8_t* body, size_t body_len, const char* token) {
  post_pending_ = true;
  post_body_ = body;
  post_len_ = body_len;
  post_token_ = token;
}

void HttpFrameSource::clearPost() {
  post_pending_ = false;
  post_body_ = nullptr;
  post_len_ = 0;
  post_token_ = nullptr;
}

TransportStatus HttpFrameSource::begin(const char* path, uint32_t timeout_ms) {
  const bool post = post_pending_;
  const uint8_t* body = post_body_;
  const size_t body_len = post_len_;
  const char* token = post_token_;
  post_pending_ = false;
  post_body_ = nullptr;
  post_len_ = 0;
  post_token_ = nullptr;
  if (post) {
    return transport_.begin_post(SERVER_HOST, SERVER_PORT, path, body, body_len,
                                 token, timeout_ms);
  }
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

SectionLoader& httpLoader() {
  static SectionLoader loader;
  return loader;
}

}  // namespace binproto

#endif
