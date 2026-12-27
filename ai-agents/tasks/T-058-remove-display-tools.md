# T-058: удаление display_test и touch_cal из проекта

- **Статус:** Готово
- **Создана:** 2026-12-27
- **Обновлена:** 2026-12-27

## Цель

Убрать из проекта отладочные окружения и исходники `display_test`, `touch_cal` и
связанные с ними варианты `dt_*`, оставив рабочую прошивку `usb` и `ota`.

## Критерии готовности

- [x] Из `firmware/platformio.ini` удалены `display_test`, `touch_cal`,
  `display_test_base` и `dt_*`.
- [x] Удалены `firmware/src/display_test.cpp` и `firmware/src/touch_cal.cpp`.
- [x] Документация и комментарии обновлены; `TOUCH_CALIBRATION`/`touchCal`
  рабочей прошивки сохранены.
- [x] Сборка `usb` проходит.

## Заметки

- Удалены только диагностические сборки и их упоминания в актуальной
  документации; исторические записи `HISTORY.md` и завершённых карточек
  оставлены как есть.
- `README.md`, `README.ru.md`, `README.es.md`, `ai-agents/FIRMWARE.md`,
  `ai-agents/DEVELOPMENT.md`, `firmware/include/config.h` приведены к двум
  окружениям: `usb` и `ota`.

## Итог

- Готово; версия 5.1.1-dev.
