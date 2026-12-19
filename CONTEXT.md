# Контекст проекта

Краткая выжимка для ИИ-агентов. Читай вместе с [TASKS.md](TASKS.md) и [HISTORY.md](HISTORY.md);
подробности — в [README.md](README.md), [VPS.md](VPS.md) и [AGENTS.md](AGENTS.md).

_Обновлено: 2026-12-19_

## Что это

DIY-часы на ESP8266 (Wemos D1 mini, PlatformIO) с дисплеем MHS-3.5", тачем, BMP280 и DHT22.
Прошивка в `firmware/` раз в минуту забирает данные у Python-сервера (`server/server.py`, aiohttp),
который в фоне собирает баланс биллинга, погоду, курсы, товары, крипту и потери и отдаёт их из кэша.
Часы также шлют показания датчиков на сервер для графиков.

## Текущее состояние

- Репозиторий: `https://github.com/AsianMoscow/diy-clock` (приватный). Ветки: `dev` (рабочая,
  в ней работают агенты), `main` (релизы, CI ставит теги `vX.Y.Z`), `feature/*`.
- Агентские файлы: `AGENTS.md`, `CLAUDE.md`, `GEMINI.md`, `.github/copilot-instructions.md`,
  `CONTEXT.md`, `TASKS.md`, `tasks/`, `HISTORY.md`.
- **Сервер перенесён на VPS (T-003, 2026-12-19).** Роутер часов `192.168.10.10` умер и с VPS
  недоступен. Теперь сервер работает на VPS `195.181.210.161` из `/opt/projects/diy-clock` (ветка
  `dev`) под systemd-службой `diy-clock-server` на `127.0.0.1:18080`. Наружу — Caddy:
  `https://clock.195-181-210-161.sslip.io` (браузер, статус) и
  `http://clock.195-181-210-161.sslip.io:8080` (часы). Все источники, включая `balance`, работают;
  секреты `BILL_LOGIN`/`BILL_PASSWORD` владелец вписал в `server/server.conf` на VPS.
  Подробности и атомы — в [tasks/T-003-vps-migration.md](tasks/T-003-vps-migration.md).
- Прошивка общается с сервером только по HTTP (`WiFiClient`, `SERVER_PORT` 8080) — TLS в ней нет.
  **Остался атом 10 (владелец):** перешить часы с компьютера в домашней сети — в
  `firmware/include/secrets.h` прописать `SERVER_HOST "clock.195-181-210-161.sslip.io"` и выполнить
  `pio run -e ota -t upload`. До этого часы стучатся на старый адрес роутера.
- На VPS отключены роутерные функции: в `NET_CHECKS` нет `@awg3pl` (и нет `ping` — у `opencode`
  нет `cap_net_raw`, Cloudflare проверяется по HTTP), `REBOOT_TOKEN` не задан, Ookla не установлен.

## Архитектура

- `server/server.py` — бэкенд целиком: источники (`balance`, `weather`, `rates`, `commodities`,
  `crypto`, `losses`, `day`), кэш `sources_cache.json`, история датчиков `history.json`,
  цитаты `quotes.txt`, Internet checker, тесты скорости, перезагрузка, API `/api/v1/*`.
- `server/run.sh` — запуск из venv с чтением `server.conf`; `install.sh` — venv и зависимости;
  `update.sh` — обновление и сторож для роутера (на VPS не используется).
- `firmware/src/main.cpp` — экраны, отрисовка, сеть, датчики; настройки — `firmware/include/config.h`,
  секреты — `firmware/include/secrets.h` (не в git).
- `deploy/` — файлы VPS: `diy-clock.service` (systemd) и `Caddyfile` (блок сайта).
- `VPS.md` — шпаргалка VPS; `REINSTALL.md` — шпаргалка роутера; `README.md` — полная документация.

## Где что менять

| Задача | Файлы |
| --- | --- |
| Логика и API сервера | `server/server.py`, `server/server.conf.example` |
| Данные для экранов | `server/quotes*.txt` |
| Прошивка: экраны, сеть, датчики | `firmware/src/main.cpp`, `firmware/include/config.h` |
| Секреты прошивки (локально) | `firmware/include/secrets.h` (не в git) |
| Деплой на VPS | `deploy/diy-clock.service`, `deploy/Caddyfile`, `VPS.md` |
| Задачи и история | `TASKS.md`, `tasks/`, `HISTORY.md`, `CONTEXT.md` |

## Ключевые инварианты

- Коммиты — в `dev`, атомарно, с записью в `HISTORY.md`.
- Сначала обновляется сервер, потом прошивка; старые часы должны продолжать работать.
- Секреты и данные не в git: `server/server.conf`, `firmware/include/secrets.h`,
  `firmware/include/local.h`, `venv/`, `history.json`, `sources_cache.json`, `facts/`.
- Caddy на VPS общий: не ломать `cz1.big-black.store`, `5ka.big-black.store`;
  не трогать службу `5ka`, `portal-dev`, `amnezia-awg2`.
- На VPS сервер слушает только `127.0.0.1:18080`; наружу — Caddy `:443` и `:8080`.
- Root-команды в этом окружении: `ssh -F /tmp/opencode/5ka_ssh_config 5ka-vps`.

## Production (VPS)

- Сервер: `195.181.210.161` (`fix-vpn`), проект `/opt/projects/diy-clock`, ветка `dev`.
- Служба: `diy-clock-server`; логи: `journalctl -u diy-clock-server -n 50 --no-pager`.
- Домен: `clock.195-181-210-161.sslip.io` (Let's Encrypt через Caddy); конфиг Caddy:
  `/etc/caddy/Caddyfile` (бэкап до правки — `/root/Caddyfile.bak.diy-clock.*`).
- Root-команды в этом окружении: `ssh -F /tmp/opencode/5ka_ssh_config 5ka-vps`.
- Проверка: `curl -fsS https://clock.195-181-210-161.sslip.io/api/v1/status` и то же по
  `http://clock.195-181-210-161.sslip.io:8080/api/v1/status`.

## Команды

```sh
python3 -m py_compile server/server.py
sh -n server/update.sh server/install.sh server/run.sh
cd firmware && pio run -e usb            # сборка прошивки
cd firmware && pio run -e ota -t upload  # OTA на 192.168.10.64
```
