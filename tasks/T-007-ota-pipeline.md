# T-007: OTA-конвейер: GitHub → VPS (сборка) → RPi voice-assistant → часы

- **Статус:** В работе
- **Создана:** 2026-12-19
- **Обновлена:** 2026-12-19

## Цель

По push в `dev` на GitHub VPS собирает прошивку из `dev`, а локальная RPi `voice-assistant`
забирает готовый бинарник и прошивает часы `ESP8266-Clock-Display.lan` по OTA. Секреты не в git.

## Критерии готовности

- [ ] GitHub webhook `push` → `https://clock.195-181-210-161.sslip.io/hooks/dev` с секретом.
- [ ] VPS-приёмник проверяет подпись `X-Hub-Signature-256`, реагирует только на `refs/heads/dev`,
  запускает сборку в фоне (одна за раз) и не падает от чужих запросов.
- [ ] Сборка `deploy/build-firmware.sh`: `git pull --ff-only` в `dev`, `pio run -e usb`,
  при успехе атомарно кладёт в `/var/lib/diy-clock/firmware/` `firmware.bin`, `espota.py`, `sha`, `version`.
- [ ] `/ota/latest`, `/ota/firmware.bin`, `/ota/espota.py` отдают данные только с токеном
  (`/etc/diy-clock/ota.token`).
- [ ] Caddy: `/hooks/dev` и `/ota/*` → `127.0.0.1:8099`, остальное → `127.0.0.1:8080`; чужие сайты целы.
- [ ] RPi `voice-assistant`: таймер раз в минуту проверяет `/ota/latest`; при новом SHA скачивает
  бинарник и `espota.py`, шьёт `ESP8266-Clock-Display.lan:8266`; повторно тот же SHA не шьёт.
- [ ] End-to-end: push в `dev` → сборка → OTA → часы показывают новую версию в `/api/v1/status`.
- [ ] `upload_port` в `platformio.ini` → `ESP8266-Clock-Display.lan`; документация обновлена.

## Атомы

| № | Атом | Статус | Коммит |
| --- | --- | --- | --- |
| 1 | Задача T-007, план, `TASKS.md` | Готово | `Документация: задача T-007 — OTA-конвейер` |
| 2 | Прошивка: `upload_port` → `ESP8266-Clock-Display.lan` | Готово | `Прошивка: upload_port на ESP8266-Clock-Display.lan` |
| 3 | VPS: `deploy/build-firmware.sh` и каталог сборок | Готово | `Сервер: сборка прошивки для OTA на VPS` |
| 4 | VPS: приёмник webhook `deploy/hook_server.py`, systemd, Caddy | Готово | `Фича: приёмник webhook и OTA-сборок на VPS` |
| 5 | RPi: `deploy/ota-update.sh` и systemd-таймер | Готово | `Фича: OTA-обновление часов с RPi по таймеру` |
| 6 | Проверка end-to-end на реальном push | Готово | `Документация: проверка OTA-конвейера` |
| 7 | Документация: VPS.md, README.md, CONTEXT.md, HISTORY.md, закрытие | Запланировано | — |

## Решения

- **Сборка на VPS** (x86_64, тулчейн PlatformIO уже стоит). RPi на aarch64 только прошивает по OTA
  через `espota.py` из той же сборки.
- **Триггер:** GitHub webhook на VPS (выбрано владельцем). RPi раз в минуту сама опрашивает VPS
  (`/ota/latest`), входящие порты на RPi не нужны.
- **Пароль OTA не задаётся** (выбор владельца). `upload_flags` в `platformio.ini` не трогаем.
- **Секреты:** webhook-секрет — `/etc/diy-clock/webhook.secret` (VPS, `chmod 600`, вне git);
  токен OTA — `/etc/diy-clock/ota.token` (VPS) и `~/.config/diy-clock/ota.token` на RPi.
  Wi-Fi/`SERVER_HOST` — `/opt/projects/diy-clock/firmware/include/secrets.h` на VPS (не в git).
- **Порты:** hook-сервис `diy-clock-hook` слушает `127.0.0.1:8099`; Caddy проксирует на него
  `/hooks/dev` и `/ota/*`, остальные пути сайта — на бэкенд часов `127.0.0.1:8080`.
- **Прошивка собирается из `dev`** с `secrets.h`, который лежит на VPS (`SERVER_HOST
  "clock.blackcamel.ru"`); `upload_port` часов в OTA-прошивке — `ESP8266-Clock-Display.lan`.

## Итог

_Заполняется при закрытии._
