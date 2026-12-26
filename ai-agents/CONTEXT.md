# Контекст проекта

Краткая выжимка для ИИ-агентов. Читай вместе с [TASKS.md](TASKS.md) и [HISTORY.md](HISTORY.md);
подробности — в [README.md](../README.md) (EN), [README.ru.md](../README.ru.md) (RU),
[VPS.md](VPS.md) и [AGENTS.md](../AGENTS.md).

_Обновлено: 2026-12-26_

## Что это

DIY-часы на ESP8266 (Wemos D1 mini, PlatformIO) с дисплеем MHS-3.5", тачем, BMP280 и DHT22.
Прошивка в `firmware/` раз в минуту забирает данные у Python-сервера (`server/server.py`, aiohttp),
который в фоне собирает баланс биллинга, погоду, курсы, товары, крипту и потери и отдаёт их из кэша.
Часы также шлют показания датчиков на сервер для графиков.

T-025: [экран «Дома»](tasks/T-025-home-graph.md) поддерживает три периода (день, неделя,
месяц) на данных истории T-022; T-023 перевёл отправку показаний на 30 минут, T-024
добавил загрузку суточной истории после старта и восстановление прогноза давления.

## Текущее состояние

- **[T-055](tasks/T-055-ota-dev-default.md), `4.10.11-dev`:** push в `dev` собирает прошивку
  и автоматически публикует её для OTA; `main` также публикует OTA. Нужно развернуть
  обновлённый `diy-clock-hook` на VPS.

- **[T-053](tasks/T-053-memory-optimization.md), `4.10.9-dev`:** EEPROM открывается только на
  операцию, история датчиков грузится после первого экрана с повторами, график питания считает
  часы одним проходом; уведомление о памяти появляется после трёх отказов. Нужна проверка на устройстве.

- **[T-052](tasks/T-052-power-graph.md), `4.10.0-dev`:** молния открывает локальный
  график питания. В EEPROM пишутся начальное состояние и смены питания, без периодических записей.

- **T-051, `4.9.1-dev`:** кнопки уведомлений, сети и таймера прижаты вправо на главном
  экране, индикатор питания перенесён вниз; таймер в верхней полосе показывает время компактно.

- **T-049, ветка `blackout`, `4.8.0-dev`:** индикатор внешнего питания и приблизительного
  заряда АКБ на главном экране, подробности и ограничения — в [карточке](tasks/T-049-blackout.md).

- **T-048, `4.7.0-dev`:** мультиязычный интерфейс часов RU/EN/ES (`core/i18n`,
  переводы в `firmware/tools/i18n.tsv`, генератор `make_i18n.py`, переключатель языка
  в настройках с сохранением в EEPROM, испанские глифы в шрифтах).
- **T-047, `4.6.3-dev`:** добавлена испанская версия обзора `README.es.md`, схема
  `assets/diagrams/device-schematic-es.png` и переключатель языков в начале всех трёх
  README; `tools/make_device_diagram.py` генерирует EN/RU/ES.
- **T-046, `4.6.2-dev`:** проект подготовлен к публикации: текущие файлы обезличены,
  `README.md` — подробный английский обзор с компонентами и схемой, `README.ru.md` —
  русская версия; схема генерируется `tools/make_device_diagram.py` в
  `assets/diagrams/device-schematic-{en,ru}.png`. Репозиторий переведён в публичный.
- **T-045, `4.6.0-dev`:** [Уведомления](SCREENS.md#уведомления) показывают текущее состояние
  интернета и события его смены (`ok/partial/down`); часы сами запрашивают
  `/api/v1/net?force=1` раз в 5 минут (первая проверка через 20 с после старта).
- **T-044, `4.5.0-dev`:** [Баланс](SCREENS.md#баланс-погода-прогноз) — модуль
  `features/balance`, шкала на главном экране, кольцо на 30 дней и QR кабинета.

- **T-043, `dev`, `4.4.1-dev`:** [интерактивная карта и карточки планет](SCREENS.md#солнечная-система).
  Генератор текстур описан в [FIRMWARE.md](FIRMWARE.md).

- **T-026–T-030, `4.3.1-dev`:** диагностика heap, фильтры JSON и сокращение буферов
  (RAM 84,3 %), стабилизация связи с подтверждением сбоя после 3 ошибок и переподключением
  Wi-Fi, центр уведомлений с колокольчиком и экраном «Уведомления» (20 событий, 240 байт).
- **T-022–T-024, `4.2.12-dev`:** сервер хранит историю датчиков 35 суток и отдаёт до
  720 часов (неделя/месяц); часы отправляют показания раз в 30 минут, после старта
  загружают суточную историю, показывают её в «Доме» и восстанавливают прогноз давления.
- **T-021, `4.1.0-dev`:** [таймер](SCREENS.md#таймер-и-калькулятор) начинает с нуля;
  при отсчёте справа от глобуса появляется кнопка с оставшимся временем.
- **T-020, `3.9.25-dev`:** новый [README](../README.md) в корне. Превью — в `assets/previews/`,
  PowerShell — в `deploy/windows/`, рабочая область — в `tools/vscode/`.
- **T-017, `3.9.22-test`:** руководства и карточки задач перенесены в `ai-agents/`. См. [обзор](../README.md)
  и [границы модулей](ARCHITECTURE.md).

- **T-012, `3.9.15-test`:** «Потери → Личный состав» открывает неделю.
  `diy-clock-week` на VPS, HTTP 8098, `server/week.py` из `test`, отдельно от `dev`.
- **T-011, `3.9.14-test`:** «Графит» теперь светлый, номер темы прежний.
  Баланс: карточки, запас на 30 дней, предупреждения. См. `preview_balance.png`.
- **T-016, `3.9.21-test`:** `firmware/src/main.cpp` разобран на 39 модулей в `app/`, `core/`,
  `ui/`, `features/`; общий заголовок — `include/app/app.h`. `main.cpp` — только `setup()`/`loop()`.
  Экраны — в `features/`, примитивы — в `ui/`, данные и датчики — в `core/`.
- **T-014, `3.9.19-test`:** на экране «Баланс» кнопка «Пополнить» открывает окно с QR-кодом
  на `https://bill.annex.pro/login/?next=/` и недостающей суммой на 30 дней; QR рисуется на
  часах, данные входа не раскрываются, при недоступности кабинета окно продолжает работать.
  См. `BILL_PAY_URL` в `config.h`.
- **T-010, `3.9.13-test`:** прогноз на сутки в стиле «Графит», карточка «На улице»,
  маски `sky` в `make_art.py`, образец `preview_forecast.png`. API прежний.

- **T-018, `3.9.23-dev`:** рабочая ветка и production — `dev`. Код `test` перенесён,
  история `main` и обеих `feature/*` сохранена без возврата старого кода.
- **T-009, `3.9.12-test`:** правила «Графита» в [DESIGN.md](DESIGN.md),
  новые экраны потерь и календаря в `preview_graphite.png`. До удержания значка глаза
  3 секунды числовые данные потерь не выводятся. Раскладка календаря — сетка 34×38
  на ячейку, справа карточка выбранной даты, калькулятор и переход к фактам.
- Репозиторий: `https://github.com/AsianMoscow/diy-clock` (публичный; текущие файлы
  обезличены, старые коммиты не переписывались).
- Агентские файлы: `AGENTS.md`, `CLAUDE.md`, `GEMINI.md`, `.github/copilot-instructions.md`,
  `CONTEXT.md`, `TASKS.md`, `tasks/`, `HISTORY.md`.
- **Версия:** единый источник — `firmware/VERSION` (`X.Y.Z`), каждый коммит поднимает её
  (шаг patch/minor/major выбирает агент). При сборке суффикс зависит от ветки: `dev`/`feature/*` и прочие — `-dev` (`3.7.1-dev`),
  `test` — `-test`, `fix` — `-fix`; на `main` версия чистая. Ветки `test` и `fix` — для проверки
  прошивки на железе. Теги `vX.Y.Z`
  ставит `deploy/windows/release.ps1` или CI на `main` по этому файлу; номеров сборки и `+N` больше нет.
- **T-005 (2026-12-19):** в Internet checker часов добавлена строка «Свой хост» — часы сами
  запрашивают `/api/v1/status` на `SERVER_HOST:SERVER_PORT`.
- **T-007 (2026-12-19), T-055 (2026-12-26):** OTA-конвейер GitHub → VPS → RPi → часы работает:
  webhook `https://clock.example.com/hooks/dev` (секрет `/etc/diy-clock/webhook.secret`),
  служба `diy-clock-hook` (:8099). С T-055 push в `dev` и `main` собирает и публикует
  `/var/lib/diy-clock/firmware/` для RPi-таймера `diy-clock-ota.timer`
  (токен `/etc/diy-clock/ota.token`): рабочая ветка `dev` прошивает часы автоматически;
  результаты сборок — в `BUILD.md`. Пароль OTA не задан.
- **T-008 (2026-12-20, `3.9.11-test`):** тема «Графит», округлые цифры, двухцветные иконки,
  меню 4×2 или 3×3 в праздник, подсветка кнопок и выбор при отпускании. Рисунки генерирует
  `firmware/tools/make_art.py`, превью — `preview.png`. Сборка из отдельной ветки `test`;
  следующая автоматическая установка из `dev` может заменить её на часах.
- **T-006 (2026-12-19):** навигация по экранам — через меню (кнопка слева снизу, сетка плиток
  с иконками: Часы, Таймер, Планеты, Курсы, Рынки, Потери, Калькулятор, Настройки, в праздник —
  «Праздник»). Пролистывание нижней полосой и стрелки убраны. Точек-индикаторов больше нет:
  нижняя полоса (касание правее кнопки меню) возвращает на главный экран. Состояние
  `menuOpen`, таймаут 60 с.
- **Сервер перенесён на VPS (T-003, 2026-12-19).** Роутер часов `192.168.10.10` умер и с VPS
  недоступен. Теперь сервер работает на VPS `203.0.113.10` из `/opt/diy-clock` (ветка
  `dev`) под systemd-службой `diy-clock-server` **напрямую на `0.0.0.0:8080`** (порт `8080/tcp`
  открыт в ufw). Часы ходят на `http://203.0.113.10:8080` (прошивка умеет только HTTP, без TLS).
  Браузер и статус — по HTTPS через Caddy: `https://clock.example.com` (`:443`) →
  `127.0.0.1:8080`; Caddy порт 8080 не занимает. Все источники, включая `balance`, работают;
  секреты `BILL_LOGIN`/`BILL_PASSWORD` владелец вписал в `server/server.conf` на VPS.
  Подробности и атомы — в [tasks/T-003-vps-migration.md](tasks/T-003-vps-migration.md).
- **Часы перешиты и выходят на связь:** в `clients` в `/api/v1/status` виден клиент
  `DIYClock/3.5.1+74*`. В `firmware/include/secrets.h` у владельца `SERVER_HOST "203.0.113.10"`.
- Важно: без `ufw allow 8080/tcp` часы снаружи не достучатся (именно это сначала и было причиной
  «Сервер недоступен»).
- На VPS отключены роутерные функции: в `NET_CHECKS` нет `@awg3pl` (и нет `ping` — у `diyclock`
  нет `cap_net_raw`, Cloudflare проверяется по HTTP), `REBOOT_TOKEN` не задан, Ookla не установлен.

## Архитектура

- `server/server.py` — бэкенд целиком: источники (`balance`, `weather`, `rates`, `commodities`,
  `crypto`, `losses`, `day`), кэш `sources_cache.json`, история датчиков `history.json`,
  цитаты `quotes.txt`, Internet checker, тесты скорости, перезагрузка, API `/api/v1/*`.
- `server/run.sh` — запуск из venv с чтением `server.conf`; `install.sh` — venv и зависимости.
- `firmware/src/main.cpp` — только `setup()`/`loop()`; логика — в `firmware/src/{app,core,ui,features}`,
  общие объявления — `firmware/include/app/app.h`; локализация — `firmware/src/core/i18n.cpp`,
  `firmware/include/core/i18n.h` и сгенерированная `i18n_table.h` из `firmware/tools/i18n.tsv`;
  настройки — `firmware/include/config.h`,
  секреты — `firmware/include/secrets.h` (не в git).
- `deploy/` — деплой: `diy-clock-server.service` (systemd, бэкенд :8080), `Caddyfile`
  (HTTPS, `/hooks/dev` и `/ota/*` → хук :8099, остальное → бэкенд), `diy-clock-hook.service`
  и `hook_server.py` (webhook GitHub для `dev`/`main` + выдача OTA-сборок), `build-firmware.sh`
  (отдельная сборка веток с публикацией для OTA), `ota-update.sh` + `diy-clock-ota.{service,timer}` (RPi:
  раз в минуту забирает сборку и шьёт `ESP8266-Clock-Display.lan`).
- `VPS.md` — шпаргалка VPS; `README.md` (EN), `README.ru.md` (RU) и `README.es.md` (ES) —
  обзоры и оглавление документации; `assets/diagrams/` — схемы устройства;
  `LICENSE` — GPL-3.0-only
  (Copyright 2026 AsianMoscow). Устаревшие роутерные `REINSTALL.md` и `server/update.sh` удалены.

## Где что менять

| Задача | Файлы |
| --- | --- |
| Логика и API сервера | `server/server.py`, `server/server.conf.example` |
| Переводы интерфейса часов | `firmware/tools/i18n.tsv`, `firmware/tools/make_i18n.py` → `firmware/include/core/i18n_table.h` |
| Данные для экранов | `server/quotes*.txt` |
| Прошивка: экраны, сеть, датчики | `firmware/src/{app,core,ui,features}`, `firmware/include/app/app.h`, `firmware/include/config.h` |
| Секреты прошивки (локально) | `firmware/include/secrets.h` (не в git) |
| Деплой на VPS | `deploy/diy-clock-server.service`, `deploy/Caddyfile`, `deploy/hook_server.py`, `deploy/build-firmware.sh`, `VPS.md` |
| OTA на RPi | `deploy/ota-update.sh`, `deploy/diy-clock-ota.{service,timer}`, `VPS.md` |
| Задачи и история | `TASKS.md`, `tasks/`, `HISTORY.md`, `CONTEXT.md` |

## Ключевые инварианты

- Коммиты — в `dev`, атомарно, с записью в `HISTORY.md`.
- Сначала обновляется сервер, потом прошивка; старые часы должны продолжать работать.
- Секреты и данные не в git: `server/server.conf`, `firmware/include/secrets.h`,
  `firmware/include/local.h`, `venv/`, `history.json`, `sources_cache.json`, `facts/`.
- Caddy на VPS общий: не ломать `site1.example.com`, `site2.example.com`;
  не трогать службу `other-service`, `other-stack`, `vpn-container`.
- На VPS сервер слушает `0.0.0.0:8080` напрямую; `8080/tcp` открыт в ufw; Caddy обслуживает
  только `:443` (HTTPS) и проксирует на `127.0.0.1:8080`. Порт 18080 не используется.
- Root-команды в этом окружении: `ssh -F ~/.ssh/config clock-vps`.

## Production (VPS)

- Сервер: `203.0.113.10` (`clock-vps`), проект `/opt/diy-clock`, ветка `dev`.
- Служба: `diy-clock-server`; логи: `journalctl -u diy-clock-server -n 50 --no-pager`.
- Домен: `clock.example.com` (Let's Encrypt через Caddy); конфиг Caddy:
  `/etc/caddy/Caddyfile` (бэкап до правки — `/etc/caddy/Caddyfile.bak.diy-clock.*`).
- Root-команды в этом окружении: `ssh -F ~/.ssh/config clock-vps`.
- Проверка: `curl -fsS https://clock.example.com/api/v1/status` и
  `curl -fsS http://203.0.113.10:8080/api/v1/status`.

## Команды

```sh
python3 -m py_compile server/server.py
sh -n server/install.sh server/run.sh
cd firmware && pio run -e usb            # сборка прошивки
cd firmware && pio run -e ota -t upload  # OTA на 192.168.10.64
```
