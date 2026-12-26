# T-053: бинарный клиент и загрузка разделов прошивки

- **Статус:** В работе
- **Создана:** 2026-12-26
- **Обновлена:** 2026-12-26

## Цель

Заменить на прошивке разбор JSON потоковым чтением бинарных кадров с фиксированными
буферами и загрузкой только нужных экрану разделов.

## Критерии готовности

- [x] Чтение кадров проверяет заголовок, версию, последовательность, границы и CRC.
- [x] Прямой LAN-транспорт через `WiFiClient` без накопления всего ответа.
- [x] Один активный запрос; незавершённый раздел не применяется; отмена при уходе.
- [x] Замеры кучи до/после и сравнение с 4.9.3-dev.

## Атомы

| № | Атом | Статус | Коммит |
| --- | --- | --- | --- |
| 1 | Модуль кадров и эталонные тесты/размеры | Готово | optimization |
| 2 | Потоковый LAN-транспорт с тайм-аутами | Готово | optimization |
| 3 | Загрузчик разделов и отмена | Готово | optimization |
| 4 | Учёт памяти и диагностика | Готово | optimization |

## Заметки и решения

- Модули размещаются в `core` (транспорт и модель кадров), загрузчики экранов —
  в `features`, координация — в `app`; общий `app.h` не расширять без нужды.
- Атом 1: `include/core/binary_protocol.h`, `src/core/binary_protocol.cpp` (чистый
  C++ без Arduino: заголовок, CRC32, сборка/разбор кадра, `StreamValidator`,
  `PayloadView`, смещения и `static_assert` размеров), host-тест
  `test/binary_protocol_host.cpp` на RPi `g++ -Werror` прошёл; сборка `usb`:
  RAM 68 236/81 920, Flash 973 201/1 044 464 байт (ориентир 4.9.3-dev:
  68 248/973 205; модуль ещё не подключён, линкер удаляет неиспользуемый код).
- Атом 2: `include/core/binary_transport.h`, `src/core/binary_transport.cpp`
  (HTTP/1.0 GET поверх `WiFiClient`, строгий разбор заголовков, Content-Type
  `application/vnd.diyclock.binary`, известный Content-Length ≤1 МиБ, запрет
  chunked, фиксированный буфер кадра 500 байт, тайм-ауты, один активный запрос,
  диагностика `FW-03` `bin-request`/`bin-head`/`bin-done`), host-тест
  `test/binary_transport_host.cpp` прошёл; сборка `usb`: RAM 68 236/81 920,
  Flash 973 201/1 044 464 байт.

- Атом 3: `include/core/binary_loader.h`, `src/core/binary_loader.cpp`,
  `test/binary_loader_host.cpp`; состояния Idle/Loading/Ready/Error, один активный
  загрузчик, временный `SectionSink` до `commit()`, отмена/повтор, host-тест на RPi
  g++ проходит; сборка `usb` RAM 68 248/81 920, Flash 973 205/1 044 464.

- Атом 4: в `diagnostics.h/.cpp` добавлена `diagStream(module, op, frames, bytes,
  heap_before, block_before)`; `BinaryTransport` запоминает heap/block в `begin` и
  печатает `bin-done frames/bytes/heap/delta/block/block_delta/frag/stack`;
  `SectionLoader` печатает `load-start/load-ready/load-cancel/load-error` под
  `#ifdef ARDUINO`. Host-тесты протокола, транспорта и загрузчика проходят; сборка
  `usb` — RAM 68 236/81 920, Flash 973 193/1 044 464. Временная проба на часах
  (`4.9.17-dev`, одна проба `/api/v2/clock` после JSON): после JSON heap 4432,
  block 2752, frag 36% и `History: Мало памяти`; после бинарного CLOCK (1 кадр,
  356 байт) heap 6944 (+2512), block 6272 (+3520), frag 10%, транспорт 34,3 мс.
  Для сравнения 4.9.3-dev: после JSON 3224, block 1616, frag 44% и та же ошибка
  истории; бинарный запас памяти достаточен для следующих экранов.

## Итог

- Готово: атомы 1–4; бинарный клиент, загрузчик и диагностика памяти готовы; сравнение на железе с 4.9.3-dev выполнено, далее T-054.
