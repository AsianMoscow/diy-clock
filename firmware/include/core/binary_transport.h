#pragma once
// Потоковый клиент бинарного API /api/v2: HTTP-заголовки и кадры по одному.
// Чистая часть (парсер, читатель кадров) собирается host-компилятором для тестов;
// сетевой адаптер на WiFiClient доступен только в прошивке (ARDUINO).

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

namespace binproto {

const uint16_t HTTP_HEAD_LINE_MAX = 96;      // включая завершающий NUL
const uint16_t HTTP_HEAD_TOTAL_MAX = 384;    // все строки заголовка и статус
const uint32_t HTTP_MAX_RESPONSE_BYTES = 1048576UL;

enum TransportStatus : uint8_t {
    TS_OK = 0,
    TS_NEED_MORE,
    TS_END,
    TS_BUSY,
    TS_ARGUMENT,
    TS_NETWORK,
    TS_TIMEOUT,
    TS_HTTP_STATUS,
    TS_HEAD_BAD,
    TS_HEAD_TOO_LARGE,
    TS_CONTENT_TYPE,
    TS_CONTENT_LENGTH,
    TS_CHUNKED,
    TS_FRAME,
    TS_STREAM,
    TS_BODY_SHORT,
    TS_BODY_LONG
};

const char* transport_status_name(TransportStatus status);

// Абстрактный поток байтов; в прошивке обёртка над WiFiClient, в тестах — память.
class BinaryByteStream {
   public:
    virtual ~BinaryByteStream() {}
    virtual int available() = 0;
    virtual int read() = 0;                 // -1, если байта нет
    virtual bool connected() = 0;
    virtual uint32_t millis() = 0;
    virtual void delayMs(uint32_t ms) = 0;
};

// Разбирает HTTP-ответ (статус и заголовки) по байтам без общего буфера ответа.
class HttpHeadParser {
   public:
    HttpHeadParser();
    void reset();
    TransportStatus feed(uint8_t byte);
    bool complete() const { return complete_; }
    int status_code() const { return status_code_; }
    uint32_t content_length() const { return content_length_; }

   private:
    TransportStatus finish_line();
    char line_[HTTP_HEAD_LINE_MAX];
    uint16_t line_len_;
    uint16_t total_;
    int status_code_;
    uint32_t content_length_;
    bool first_line_;
    bool status_seen_;
    bool content_type_seen_;
    bool content_length_seen_;
    bool complete_;
};

// Читает ровно len байт с общим тайм-аутом на операцию.
TransportStatus read_exact(BinaryByteStream& stream, uint8_t* dst, size_t len,
                           uint32_t timeout_ms);

// Читает HTTP-статус и заголовки до пустой строки, не поглощая payload.
TransportStatus read_http_head(BinaryByteStream& stream, HttpHeadParser& head,
                               uint32_t timeout_ms);

// Читает кадры из тела ответа в фиксированный буфер 500 байт.
// next() возвращает TS_OK с очередным кадром, TS_END после LAST и всех байтов тела.
class StreamFrameReader {
   public:
    StreamFrameReader();
    void reset(BinaryByteStream* stream, uint32_t content_length,
               uint32_t timeout_ms);
    TransportStatus next(FrameInfo& out);
    uint32_t frames_read() const { return frames_; }
    uint32_t bytes_read() const { return bytes_read_; }

   private:
    TransportStatus accept_frame(const FrameInfo& info);
    BinaryByteStream* stream_;
    uint32_t content_length_;
    uint32_t remaining_;
    uint32_t timeout_ms_;
    uint32_t frames_;
    uint32_t bytes_read_;
    StreamValidator validator_;
    uint8_t frame_[MAX_FRAME_SIZE];
};

#ifdef ARDUINO
class WiFiByteStream : public BinaryByteStream {
   public:
    WiFiByteStream();
    ~WiFiByteStream();
    bool connect(const char* host, uint16_t port, uint32_t timeout_ms);
    bool write_all(const uint8_t* data, size_t len, uint32_t timeout_ms);
    void stop();
    int available() override;
    int read() override;
    bool connected() override;
    uint32_t millis() override;
    void delayMs(uint32_t ms) override;

   private:
    void* client_;
};

// Один активный HTTP-запрос GET/POST на сокете; кадры читаются по одному через next().
class BinaryTransport {
   public:
    BinaryTransport();
    ~BinaryTransport();
    TransportStatus begin(const char* host, uint16_t port, const char* path,
                          uint32_t timeout_ms);
    // POST с телом (до 500 байт) и необязательным заголовком X-Token.
    TransportStatus begin_post(const char* host, uint16_t port, const char* path,
                               const uint8_t* body, size_t body_len,
                               const char* token, uint32_t timeout_ms);
    TransportStatus next(FrameInfo& out);
    void close();
    bool active() const { return active_; }
    int http_status() const { return head_.status_code(); }
    uint32_t content_length() const { return head_.content_length(); }
    uint32_t frames_read() const { return reader_.frames_read(); }

   private:
    TransportStatus begin_impl(const char* host, uint16_t port, const char* path,
                               bool post, const uint8_t* body, size_t body_len,
                               const char* token, uint32_t timeout_ms);
    WiFiByteStream stream_;
    HttpHeadParser head_;
    StreamFrameReader reader_;
    bool active_;
    bool diag_closed_;
  uint32_t heap_before_;
  uint32_t block_before_;
    static BinaryTransport* current_;
    BinaryTransport(const BinaryTransport&) = delete;
    BinaryTransport& operator=(const BinaryTransport&) = delete;
};
#endif

}  // namespace binproto
