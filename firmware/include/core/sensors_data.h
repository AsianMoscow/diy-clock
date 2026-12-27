#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"

// Сборка кадра SENSORS_REQUEST (/api/v2/sensors) для отправки датчиков.
namespace binproto {

struct SensorReading {
  bool has_t = false;
  bool has_h = false;
  bool has_p = false;
  float t = 0;   // °C
  float h = 0;   // %
  float p = 0;   // гПа
};

// Собирает полный кадр SENSORS_REQUEST (32 байта) в out.
// Поля вне диапазонов контракта (t -40..80, h 0..100, p 300..1200) не включаются;
// если не осталось ни одного показания, возвращает 0.
size_t build_sensors_request(const SensorReading& reading, uint8_t* out, size_t cap);

}  // namespace binproto
