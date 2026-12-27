# T-054: перевод функций часов на бинарные данные и удаление JSON

- **Статус:** Готово
- **Создана:** 2026-12-26
- **Обновлена:** 2026-12-26

## Цель

Перевести экраны и действия часов на бинарные разделы, загружаемые по открытию,
и полностью удалить ArduinoJson и временные JSON-маршруты RPi.

## Критерии готовности

- [x] Нет общей загрузки истории при старте; активный экран читает свою основу.
- [x] История, прогноз, цитата, факты, неделя, сеть, скорость и датчики бинарные.
- [x] Отсутствующие значения и ошибки отображаются как раньше.
- [x] `JsonDocument`, фильтры и зависимость ArduinoJson удалены.
- [x] Сборки `usb`, `display_test`, `touch_cal`; сравнение RAM/Flash.

## Атомы

| № | Атом | Статус | Коммит |
| --- | --- | --- | --- |
| 1 | Запуск и главный экран без общей загрузки и истории | Готово | optimization |
| 2 | История по открытию графика | Готово | optimization |
| 3 | Прогноз и погодные окна | Готово | optimization |
| 4 | Цитата и факты дня, RU/EN/ES | Готово | optimization |
| 5 | Неделя из семи записей | Готово | optimization |
| 6 | Сеть, скорость, состояние и перезагрузка | Готово | optimization |
| 7 | Отправка датчиков бинарно | Готово | optimization |
| 8 | Удаление JSON, ArduinoJson и старых маршрутов | Готово | optimization |

## Заметки и решения

- Постоянные массивы экрана сохраняются; объединение буферов неактивных экранов —
  отдельная задача после замеров.

- Атом 2: `history_data.h/.cpp` разбирает `HISTORY_META`/`HISTORY_POINTS`;
  `HistorySink` копит точки в staging-буферах и применяет их только после
  полного ответа (`commit`), поэтому обрыв не смешивает старые и новые данные.
  `requestHistory` переведён на `/api/v2/history`; host-тест `history_data`
  проходит; сборка `usb`: RAM 70 912/81 920, Flash 974 085/1 044 464.
- Атом 4: `core/blob_data.h/.cpp` разбирает `QUOTE_META` и `BLOB_CHUNK`;
  `QuoteSink` и `DaySink` собирают данные до `commit`, цитата — `/api/v2/quote`
  (автор до 79 байт, текст UTF-8 до 911 байт), факты дня — `/api/v2/day`
  (только BLOB, разбор строк сохранён). Host-тест `blob_data_host.cpp` OK;
  сборка `usb`: RAM 72 556/81 920 (88,6 %), Flash 974 473/1 044 464 (93,3 %).
- Атом 5: `core/week_data.h/.cpp` разбирает `WEEK` (86 байт, 7 записей);
  `WeekSink` в `features/popups.cpp` заполняет `weekDays` (label `ДД.ММ`, count
  с ограничением -1…99999, temp сентинел → `NO_VAL`, код иконки), `fetchWeek()`
  переведён на `/api/v2/week`. Host-тест `week_data_host.cpp` OK; сборка `usb`:
  RAM 72 720/81 920 (88,8 %), Flash 973 237/1 044 464 (93,2 %).
- Атом 6: `core/net_data.h/.cpp` (`NET_INFO`, `NET_CHECK`, `STATUS`),
  `core/speed_data.h/.cpp` (`SPEED`, `OOKLA`), `core/result_data.h/.cpp`
  (`RESULT`/`ERROR`); транспорт получил POST с телом и `X-Token`. `fetchNet`
  и `postReboot` переведены на `/api/v2/net`, `/api/v2/status` и
  `/api/v2/reboot`; `speedRequest`/`ooklaRequest` — на `/api/v2/speed` и
  `/api/v2/ookla` (GET-опрос, POST-запуск), ошибки и счётчик неудачных опросов
  сохранены. Host-тесты `net_data`, `speed_data`, `result_data` OK; сборка `usb`:
  RAM 74 156/81 920 (90,5 %), Flash 963 361/1 044 464 (92,2 %).
- Атом 7: `core/sensors_data.h/.cpp` собирает кадр `SENSORS_REQUEST` (маска t/h/p,
  масштабы ×100/×10/×100, отсутствующие и вне диапазонов поля не включаются);
  `postSensors()` отправляет кадр POST на `/api/v2/sensors` и ждёт `RESULT` с кодом
  `OK`. Host-тест `sensors_data_host.cpp` OK; сборка `usb`: RAM 74 456/81 920
  (90,9 %), Flash 958 437/1 044 464 (91,8 %).
- Атом 8: удалены `ArduinoJson`, `JsonDocument`, `JsonVariant`, фильтры,
  `deserializeJson`, `jInt`/`jFloat`, JSON-прототипы и неиспользуемые
  `parseIcon`/`parseNetLevel`/`readSection`/`readQuote`/`readLoss`/`speedHttp`,
  `API_PATH`, `WEEK_PORT` и остатки `HTTPClient`; зависимость ArduinoJson убрана
  из `platformio.ini`. В `server/server.py` добавлены `register_legacy_json_routes`
  и `make_app(legacy_json=True)`; RPi (`pi_server.build_app`) собирает приложение
  без `/api/v1`, только `/api/v2`, `/weather`, `/losses`. RPi обновлён и
  перезапущен: `/api/v2/clock` 200, `/api/v1/clock` 404, `/weather` и `/losses`
  200. Серверные тесты: 66 OK. Сборки: `usb` RAM 74 456/81 920 (90,9 %),
  Flash 958 437/1 044 464 (91,8 %); `display_test` RAM 29 608/81 920 (36,1 %),
  Flash 327 815/1 044 464 (31,4 %); `touch_cal` RAM 28 692/81 920 (35,0 %),
  Flash 327 239/1 044 464 (31,3 %). Сравнение с 4.9.3-dev (`usb`: RAM
  68 248/81 920, Flash 973 205/1 044 464): RAM +6 208 Б, Flash −14 768 Б.

- Исправление после выкладки (T-055, атом 2, 4.9.27): на железе первый образ
  4.9.26 не проходил `memAvailable` из-за статических sink'ов и отдельных
  загрузчиков (RAM 74 456 Б, heap 1 960 Б после Wi-Fi). Введён один
  `httpLoader()`/`httpSource()`, staging истории/цитаты/сети перенесён на
  время запроса; RAM `usb` 70 292/81 920 Б, Flash 956 649/1 044 464 Б.
  Прошивка 4.9.27-dev проверена на часах владельцем: экраны и действия
  работают.

## Итог

- Готово: атомы 1–8; все экраны и действия на бинарных кадрах, ArduinoJson и
  старые маршруты RPi удалены; далее T-055 — переключение часов на RPi.
