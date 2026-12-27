#ifndef CORE_BINARY_PROTOCOL_H
#define CORE_BINARY_PROTOCOL_H

// Протокол бинарных кадров DIY-часов (/api/v2, см. ai-agents/BINARY_API.md).
// Модуль не зависит от Arduino, чтобы эталонные проверки собирались на хосте.

#include <stddef.h>
#include <stdint.h>

namespace binproto {

constexpr uint8_t MAGIC[4] = {'D', 'C', 'L', 'K'};
constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_SIZE = 20;
constexpr size_t MAX_PAYLOAD = 480;
constexpr size_t MAX_FRAME_SIZE = HEADER_SIZE + MAX_PAYLOAD;
constexpr uint16_t FLAG_LAST = 0x0001;

constexpr int16_t NO_VAL_I16 = -32768;
constexpr int32_t NO_VALUE_I32 = (-2147483647 - 1);
constexpr uint16_t NO_TIME_U16 = 0xFFFF;

enum FrameType : uint8_t {
  FT_ERROR = 0x01,
  FT_RESULT = 0x02,
  FT_CLOCK = 0x10,
  FT_FORECAST = 0x20,
  FT_HISTORY_META = 0x30,
  FT_HISTORY_POINTS = 0x31,
  FT_BLOB_CHUNK = 0x32,
  FT_WEEK = 0x40,
  FT_QUOTE_META = 0x50,
  FT_NET_INFO = 0x70,
  FT_NET_CHECK = 0x71,
  FT_SPEED = 0x72,
  FT_OOKLA = 0x73,
  FT_STATUS = 0x80,
  FT_SENSORS_REQUEST = 0x90,
};

enum ErrorCode : uint16_t {
  EC_OK = 0,
  EC_BAD_REQUEST = 1,
  EC_UNKNOWN_RESOURCE = 2,
  EC_NO_DATA = 3,
  EC_DISABLED = 4,
  EC_BAD_TOKEN = 5,
  EC_SOURCE_UNAVAILABLE = 6,
  EC_INTERNAL = 7,
  EC_TOO_LARGE = 8,
  EC_UNSUPPORTED_VERSION = 9,
};

enum FrameStatus : uint8_t {
  PROTO_OK = 0,
  PROTO_SHORT_HEADER,
  PROTO_BAD_MAGIC,
  PROTO_BAD_VERSION,
  PROTO_UNKNOWN_TYPE,
  PROTO_BAD_FLAGS,
  PROTO_TOO_LARGE,
  PROTO_TRUNCATED,
  PROTO_EXTRA_BYTES,
  PROTO_BAD_CRC,
  PROTO_BAD_SEQUENCE,
  PROTO_BAD_REVISION,
  PROTO_AFTER_LAST,
  PROTO_MISSING_LAST,
  PROTO_BUFFER_TOO_SMALL,
  PROTO_BAD_ARGUMENT,
};

inline bool is_known_type(uint8_t type) {
  switch (type) {
    case FT_ERROR:
    case FT_RESULT:
    case FT_CLOCK:
    case FT_FORECAST:
    case FT_HISTORY_META:
    case FT_HISTORY_POINTS:
    case FT_BLOB_CHUNK:
    case FT_WEEK:
    case FT_QUOTE_META:
    case FT_NET_INFO:
    case FT_NET_CHECK:
    case FT_SPEED:
    case FT_OOKLA:
    case FT_STATUS:
    case FT_SENSORS_REQUEST:
      return true;
    default:
      return false;
  }
}

inline uint16_t read_u16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) |
         static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8);
}

inline int16_t read_i16(const uint8_t* p) {
  return static_cast<int16_t>(read_u16(p));
}

inline uint32_t read_u32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

inline int32_t read_i32(const uint8_t* p) {
  return static_cast<int32_t>(read_u32(p));
}

inline void write_u16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value & 0xFF);
  p[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

inline void write_u32(uint8_t* p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value & 0xFF);
  p[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

// CRC32 IEEE; crc=0 — начало потока, дальше можно передавать предыдущий результат.
uint32_t crc32_ieee(const uint8_t* data, size_t len, uint32_t crc = 0);

// Размеры payload по контракту.
constexpr size_t ERROR_RESULT_PAYLOAD_SIZE = 4;
constexpr size_t CLOCK_PAYLOAD_SIZE = 336;
constexpr size_t FORECAST_PAYLOAD_SIZE = 152;
constexpr size_t HISTORY_META_PAYLOAD_SIZE = 12;
constexpr size_t WEEK_PAYLOAD_SIZE = 86;
constexpr size_t QUOTE_META_BASE_SIZE = 12;
constexpr size_t BLOB_CHUNK_HEAD_SIZE = 6;
constexpr size_t BLOB_CHUNK_MAX = 474;
constexpr size_t NET_INFO_PAYLOAD_SIZE = 16;
constexpr size_t NET_CHECK_BASE_SIZE = 8;
constexpr size_t NET_CHECK_MAX = 8;
constexpr size_t SPEED_BASE_SIZE = 20;
constexpr size_t OOKLA_BASE_SIZE = 32;
constexpr size_t STATUS_BASE_SIZE = 8;
constexpr size_t SENSORS_REQUEST_PAYLOAD_SIZE = 12;

// CLOCK (336 байт).
constexpr size_t CLOCK_TS = 0;
constexpr size_t CLOCK_NET_STATE = 4;
constexpr size_t CLOCK_NET_OK = 5;
constexpr size_t CLOCK_NET_TOTAL = 6;
constexpr size_t CLOCK_NET_AGE = 8;
constexpr size_t CLOCK_BALANCE_HEADER = 12;
constexpr size_t CLOCK_BALANCE_VAL = 18;
constexpr size_t CLOCK_WEATHER_HEADER = 24;
constexpr size_t CLOCK_WEATHER_TEMP = 30;
constexpr size_t CLOCK_WEATHER_ICON = 32;
constexpr size_t CLOCK_WEATHER_RISE = 34;
constexpr size_t CLOCK_WEATHER_SET = 36;
constexpr size_t CLOCK_WEATHER_DESC = 38;
constexpr size_t CLOCK_RATES_HEADER = 86;
constexpr size_t CLOCK_RATES_FIRST = 92;
constexpr size_t CLOCK_COMMODITIES_HEADER = 162;
constexpr size_t CLOCK_COMMODITIES_FIRST = 168;
constexpr size_t CLOCK_CRYPTO_HEADER = 224;
constexpr size_t CLOCK_CRYPTO_FIRST = 230;
constexpr size_t CLOCK_LOSSES_HEADER = 286;
constexpr size_t CLOCK_LOSSES_DAY = 292;
constexpr size_t CLOCK_LOSSES_FIRST = 296;

// Общие размеры записей CLOCK.
constexpr size_t SECTION_SIZE = 6;   // flags, резерв, age i32
constexpr size_t QUOTE_SIZE = 14;    // flags, резерв, val/chg/pct i32
constexpr size_t LOSS_SIZE = 8;      // total i32, inc i32

// FORECAST (152 байта).
constexpr size_t FORECAST_TEMP = 0;
constexpr size_t FORECAST_FEELS = 2;
constexpr size_t FORECAST_HUM = 4;
constexpr size_t FORECAST_TMAX = 6;
constexpr size_t FORECAST_TMIN = 8;
constexpr size_t FORECAST_POP = 10;
constexpr size_t FORECAST_PRESS = 12;
constexpr size_t FORECAST_WIND = 14;
constexpr size_t FORECAST_GUST = 16;
constexpr size_t FORECAST_UV = 18;
constexpr size_t FORECAST_PSUM = 20;
constexpr size_t FORECAST_DAYLEN = 22;
constexpr size_t FORECAST_ICON = 26;
constexpr size_t FORECAST_HOURS_COUNT = 27;
constexpr size_t FORECAST_WDIR = 28;
constexpr size_t FORECAST_DESC = 36;
constexpr size_t FORECAST_RISE = 84;
constexpr size_t FORECAST_SET = 86;
constexpr size_t FORECAST_HOURS = 88;
constexpr size_t FORECAST_HOUR_SIZE = 8;
constexpr size_t FORECAST_HOURS_MAX = 8;

// HISTORY.
constexpr size_t HISTORY_META_END = 0;
constexpr size_t HISTORY_META_STEP = 4;
constexpr size_t HISTORY_META_POINTS = 8;
constexpr size_t HISTORY_META_FIELDS = 10;
constexpr size_t HISTORY_POINTS_HEAD_SIZE = 4;
constexpr size_t HISTORY_POINTS_START = 0;
constexpr size_t HISTORY_POINTS_COUNT = 2;
constexpr uint8_t HISTORY_FIELD_T = 0x01;
constexpr uint8_t HISTORY_FIELD_H = 0x02;
constexpr uint8_t HISTORY_FIELD_P = 0x04;

// BLOB_CHUNK.
constexpr size_t BLOB_OFFSET = 0;
constexpr size_t BLOB_TOTAL = 2;
constexpr size_t BLOB_LENGTH = 4;

// WEEK.
constexpr size_t WEEK_COUNT = 0;
constexpr size_t WEEK_ROWS = 2;
constexpr size_t WEEK_ROW_SIZE = 12;

// QUOTE_META.
constexpr size_t QUOTE_COUNT = 0;
constexpr size_t QUOTE_INDEX = 4;
constexpr size_t QUOTE_TEXT_LEN = 8;
constexpr size_t QUOTE_AUTHOR_LEN = 10;
constexpr size_t QUOTE_AUTHOR = 12;

// NET_INFO / NET_CHECK.
constexpr size_t NET_INFO_STATE = 0;
constexpr size_t NET_INFO_OK = 1;
constexpr size_t NET_INFO_TOTAL = 2;
constexpr size_t NET_INFO_AGE = 4;
constexpr size_t NET_INFO_UPTIME = 8;
constexpr size_t NET_INFO_LOAD = 12;
constexpr size_t NET_CHECK_INDEX = 0;
constexpr size_t NET_CHECK_COUNT = 1;
constexpr size_t NET_CHECK_FLAGS = 2;
constexpr size_t NET_CHECK_NAME_LEN = 3;
constexpr size_t NET_CHECK_MS = 4;
constexpr size_t NET_CHECK_ERR_LEN = 6;
constexpr size_t NET_CHECK_NAME = 8;
constexpr uint8_t NET_CHECK_FLAG_OK = 0x01;
constexpr uint8_t NET_CHECK_FLAG_HAS_MS = 0x02;

// SPEED.
constexpr size_t SPEED_FLAGS = 0;
constexpr size_t SPEED_CUR = 2;
constexpr size_t SPEED_AVG = 6;
constexpr size_t SPEED_MB = 10;
constexpr size_t SPEED_SEC = 14;
constexpr size_t SPEED_ERR_LEN = 18;
constexpr size_t SPEED_ERR = 20;
constexpr uint8_t SPEED_FLAG_RUNNING = 0x01;
constexpr uint8_t SPEED_FLAG_DONE = 0x02;

// OOKLA.
constexpr size_t OOKLA_FLAGS = 0;
constexpr size_t OOKLA_PHASE = 1;
constexpr size_t OOKLA_PING = 4;
constexpr size_t OOKLA_JITTER = 8;
constexpr size_t OOKLA_DL = 12;
constexpr size_t OOKLA_UL = 16;
constexpr size_t OOKLA_LOSS = 20;
constexpr size_t OOKLA_PROGRESS = 24;
constexpr size_t OOKLA_SERVER_LEN = 28;
constexpr size_t OOKLA_ISP_LEN = 29;
constexpr size_t OOKLA_ERR_LEN = 30;
constexpr size_t OOKLA_STRINGS = 32;

// STATUS.
constexpr size_t STATUS_PROTOCOL = 0;
constexpr size_t STATUS_VERSION_LEN = 2;
constexpr size_t STATUS_UPTIME = 4;
constexpr size_t STATUS_VERSION = 8;

// SENSORS_REQUEST.
constexpr size_t SENSORS_MASK = 0;
constexpr size_t SENSORS_T = 2;
constexpr size_t SENSORS_H = 4;
constexpr size_t SENSORS_P = 6;
constexpr uint8_t SENSOR_T = 0x01;
constexpr uint8_t SENSOR_H = 0x02;
constexpr uint8_t SENSOR_P = 0x04;

struct Header {
  uint8_t version = 0;
  uint8_t type = 0;
  uint16_t flags = 0;
  uint16_t seq = 0;
  uint32_t revision = 0;
  uint16_t payload_len = 0;
  uint32_t crc = 0;
};

struct FrameInfo {
  Header header;
  const uint8_t* payload = nullptr;
  size_t size = 0;

  bool last() const { return (header.flags & FLAG_LAST) != 0; }
};

// Проверяет 20-байтный заголовок (без payload).
FrameStatus parse_header(const uint8_t* data, size_t len, Header& out);

// Проверяет ровно один кадр: len == HEADER_SIZE + payload_len, CRC и т.д.
FrameStatus parse_frame(const uint8_t* data, size_t len, FrameInfo& out);

// Собирает кадр с CRC в out; возвращает размер или 0 при ошибке.
size_t build_frame(uint8_t* out, size_t cap, uint8_t type,
                   const uint8_t* payload, uint16_t payload_len,
                   uint16_t seq, uint32_t revision, bool last,
                   FrameStatus* status = nullptr);

// Проверяет последовательность, ревизию и LAST в потоке кадров одного ответа.
class StreamValidator {
 public:
  StreamValidator() { reset(); }
  void reset();
  FrameStatus accept(const FrameInfo& frame);
  FrameStatus finish() const;
  bool started() const { return started_; }
  bool finished() const { return finished_; }
  uint16_t next_seq() const { return next_seq_; }
  uint32_t revision() const { return revision_; }

 private:
  bool started_;
  bool finished_;
  uint16_t next_seq_;
  uint32_t revision_;
};

// Безопасное чтение полей payload с проверкой границ.
class PayloadView {
 public:
  PayloadView() : data_(nullptr), len_(0) {}
  PayloadView(const uint8_t* data, size_t len) : data_(data), len_(len) {}

  const uint8_t* data() const { return data_; }
  size_t size() const { return len_; }
  bool has(size_t offset, size_t count) const;
  bool u8(size_t offset, uint8_t& value) const;
  bool u16(size_t offset, uint16_t& value) const;
  bool i16(size_t offset, int16_t& value) const;
  bool u32(size_t offset, uint32_t& value) const;
  bool i32(size_t offset, int32_t& value) const;
  bool bytes(size_t offset, size_t count, const uint8_t*& value) const;
  bool cstring(size_t offset, size_t field_size, const char*& value) const;

 private:
  const uint8_t* data_;
  size_t len_;
};

}  // namespace binproto

#endif  // CORE_BINARY_PROTOCOL_H
