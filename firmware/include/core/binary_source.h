#pragma once
#ifdef ARDUINO

#include "core/binary_loader.h"
#include "core/binary_transport.h"

namespace binproto {

// Адаптер потокового HTTP-транспорта RPi к загрузчику разделов.
class HttpFrameSource : public FrameSource {
 public:
  TransportStatus begin(const char* path, uint32_t timeout_ms) override;
  TransportStatus next(FrameInfo& out) override;
  void close() override;
  int httpStatus() const;
  uint32_t contentLength() const;

 private:
  BinaryTransport transport_;
};

HttpFrameSource& httpSource();

}  // namespace binproto

#endif
