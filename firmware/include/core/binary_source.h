#pragma once
#ifdef ARDUINO

#include "core/binary_loader.h"
#include "core/binary_transport.h"

namespace binproto {

// Адаптер потокового HTTP-транспорта RPi к загрузчику разделов.
class HttpFrameSource : public FrameSource {
 public:
  // Следующий begin() выполнит POST с телом и необязательным X-Token
  // (тело должно жить до завершения begin()). Без вызова — обычный GET.
  void setPost(const uint8_t* body, size_t body_len, const char* token);
  void clearPost();
  TransportStatus begin(const char* path, uint32_t timeout_ms) override;
  TransportStatus next(FrameInfo& out) override;
  void close() override;
  int httpStatus() const;
  uint32_t contentLength() const;

 private:
  BinaryTransport transport_;
  bool post_pending_ = false;
  const uint8_t* post_body_ = nullptr;
  size_t post_len_ = 0;
  const char* post_token_ = nullptr;
};

HttpFrameSource& httpSource();
// Один загрузчик на все разделы: одновременно допускается только один запрос.
SectionLoader& httpLoader();

}  // namespace binproto

#endif
