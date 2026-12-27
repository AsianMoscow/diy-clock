#include "core/binary_protocol.h"

namespace binproto {

static_assert(HEADER_SIZE == 20, "заголовок протокола должен быть 20 байт");
static_assert(MAX_FRAME_SIZE == 500, "максимальный кадр протокола должен быть 500 байт");
static_assert(BLOB_CHUNK_HEAD_SIZE + BLOB_CHUNK_MAX <= MAX_PAYLOAD,
              "BLOB_CHUNK не должен превышать payload");
static_assert(CLOCK_RATES_FIRST + 5 * QUOTE_SIZE == CLOCK_COMMODITIES_HEADER,
              "раскладка курсов CLOCK");
static_assert(CLOCK_COMMODITIES_FIRST + 4 * QUOTE_SIZE == CLOCK_CRYPTO_HEADER,
              "раскладка товаров CLOCK");
static_assert(CLOCK_CRYPTO_FIRST + 4 * QUOTE_SIZE == CLOCK_LOSSES_HEADER,
              "раскладка крипты CLOCK");
static_assert(CLOCK_LOSSES_FIRST + 5 * LOSS_SIZE == CLOCK_PAYLOAD_SIZE,
              "раскладка потерь CLOCK");
static_assert(FORECAST_HOURS + FORECAST_HOURS_MAX * FORECAST_HOUR_SIZE ==
                  FORECAST_PAYLOAD_SIZE,
              "раскладка часов FORECAST");
static_assert(WEEK_ROWS + 7 * WEEK_ROW_SIZE == WEEK_PAYLOAD_SIZE,
              "раскладка WEEK");
static_assert(SENSORS_REQUEST_PAYLOAD_SIZE == 12, "размер SENSORS_REQUEST");

uint32_t crc32_ieee(const uint8_t* data, size_t len, uint32_t crc) {
  uint32_t c = crc ^ 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    c ^= data[i];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
  }
  return c ^ 0xFFFFFFFFu;
}

FrameStatus parse_header(const uint8_t* data, size_t len, Header& out) {
  if (!data || len < HEADER_SIZE) return PROTO_SHORT_HEADER;
  if (data[0] != MAGIC[0] || data[1] != MAGIC[1] ||
      data[2] != MAGIC[2] || data[3] != MAGIC[3]) {
    return PROTO_BAD_MAGIC;
  }
  Header h;
  h.version = data[4];
  h.type = data[5];
  h.flags = read_u16(data + 6);
  h.seq = read_u16(data + 8);
  h.revision = read_u32(data + 10);
  h.payload_len = read_u16(data + 14);
  h.crc = read_u32(data + 16);
  if (h.version != VERSION) return PROTO_BAD_VERSION;
  if (!is_known_type(h.type)) return PROTO_UNKNOWN_TYPE;
  if (h.flags & ~FLAG_LAST) return PROTO_BAD_FLAGS;
  if (h.payload_len > MAX_PAYLOAD) return PROTO_TOO_LARGE;
  out = h;
  return PROTO_OK;
}

FrameStatus parse_frame(const uint8_t* data, size_t len, FrameInfo& out) {
  Header h;
  FrameStatus st = parse_header(data, len, h);
  if (st != PROTO_OK) return st;
  const size_t expected = HEADER_SIZE + static_cast<size_t>(h.payload_len);
  if (len < expected) return PROTO_TRUNCATED;
  if (len > expected) return PROTO_EXTRA_BYTES;
  const uint8_t* payload = data + HEADER_SIZE;
  uint32_t crc = crc32_ieee(data, 16);
  crc = crc32_ieee(payload, h.payload_len, crc);
  if (crc != h.crc) return PROTO_BAD_CRC;
  out.header = h;
  out.payload = payload;
  out.size = expected;
  return PROTO_OK;
}

size_t build_frame(uint8_t* out, size_t cap, uint8_t type,
                   const uint8_t* payload, uint16_t payload_len,
                   uint16_t seq, uint32_t revision, bool last,
                   FrameStatus* status) {
  FrameStatus st = PROTO_OK;
  if (!out || (payload_len > 0 && !payload)) {
    st = PROTO_BAD_ARGUMENT;
  } else if (!is_known_type(type)) {
    st = PROTO_UNKNOWN_TYPE;
  } else if (payload_len > MAX_PAYLOAD) {
    st = PROTO_TOO_LARGE;
  } else if (cap < HEADER_SIZE + static_cast<size_t>(payload_len)) {
    st = PROTO_BUFFER_TOO_SMALL;
  }
  if (st != PROTO_OK) {
    if (status) *status = st;
    return 0;
  }
  out[0] = MAGIC[0];
  out[1] = MAGIC[1];
  out[2] = MAGIC[2];
  out[3] = MAGIC[3];
  out[4] = VERSION;
  out[5] = type;
  write_u16(out + 6, last ? FLAG_LAST : 0);
  write_u16(out + 8, seq);
  write_u32(out + 10, revision);
  write_u16(out + 14, payload_len);
  if (payload_len > 0) {
    for (uint16_t i = 0; i < payload_len; ++i) out[HEADER_SIZE + i] = payload[i];
  }
  uint32_t crc = crc32_ieee(out, 16);
  crc = crc32_ieee(out + HEADER_SIZE, payload_len, crc);
  write_u32(out + 16, crc);
  if (status) *status = PROTO_OK;
  return HEADER_SIZE + static_cast<size_t>(payload_len);
}

void StreamValidator::reset() {
  started_ = false;
  finished_ = false;
  next_seq_ = 0;
  revision_ = 0;
}

FrameStatus StreamValidator::accept(const FrameInfo& frame) {
  if (finished_) return PROTO_AFTER_LAST;
  if (!started_) {
    if (frame.header.seq != 0) return PROTO_BAD_SEQUENCE;
    started_ = true;
    revision_ = frame.header.revision;
    next_seq_ = 1;
  } else {
    if (frame.header.seq != next_seq_) return PROTO_BAD_SEQUENCE;
    if (frame.header.revision != revision_) return PROTO_BAD_REVISION;
    if (next_seq_ == 0xFFFF) {
      // После seq 65535 номера исчерпаны: ответ ограничен 65536 кадрами.
      return PROTO_BAD_SEQUENCE;
    }
    ++next_seq_;
  }
  if (frame.last()) finished_ = true;
  return PROTO_OK;
}

FrameStatus StreamValidator::finish() const {
  return (started_ && finished_) ? PROTO_OK : PROTO_MISSING_LAST;
}

bool PayloadView::has(size_t offset, size_t count) const {
  return data_ != nullptr && offset <= len_ && count <= len_ - offset;
}

bool PayloadView::u8(size_t offset, uint8_t& value) const {
  if (!has(offset, 1)) return false;
  value = data_[offset];
  return true;
}

bool PayloadView::u16(size_t offset, uint16_t& value) const {
  if (!has(offset, 2)) return false;
  value = read_u16(data_ + offset);
  return true;
}

bool PayloadView::i16(size_t offset, int16_t& value) const {
  if (!has(offset, 2)) return false;
  value = read_i16(data_ + offset);
  return true;
}

bool PayloadView::u32(size_t offset, uint32_t& value) const {
  if (!has(offset, 4)) return false;
  value = read_u32(data_ + offset);
  return true;
}

bool PayloadView::i32(size_t offset, int32_t& value) const {
  if (!has(offset, 4)) return false;
  value = read_i32(data_ + offset);
  return true;
}

bool PayloadView::bytes(size_t offset, size_t count, const uint8_t*& value) const {
  if (!has(offset, count)) return false;
  value = data_ + offset;
  return true;
}

bool PayloadView::cstring(size_t offset, size_t field_size, const char*& value) const {
  if (field_size == 0 || !has(offset, field_size)) return false;
  const uint8_t* p = data_ + offset;
  // Строка должна быть завершена NUL внутри поля (NUL-дополнение по контракту).
  bool terminated = false;
  for (size_t i = 0; i < field_size; ++i) {
    if (p[i] == 0) {
      terminated = true;
      break;
    }
  }
  if (!terminated) return false;
  value = reinterpret_cast<const char*>(p);
  return true;
}

}  // namespace binproto
