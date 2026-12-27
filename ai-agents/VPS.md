# Сервер часов на VPS

> **Текущее состояние (2026-12-27, T-055):** API и данные часов перенесены на Raspberry Pi
> (`192.168.1.200:8080`). На VPS `diy-clock-server` и `diy-clock-week` остановлены и
> выключены; активен только `diy-clock-hook` (webhook, сборка, OTA-конвейер). Разделы про
> установку и обслуживание старого API VPS ниже оставлены для истории и отката.


## Правила эксплуатации для агентов

- **VPS (только OTA-инфраструктура):** `203.0.113.10` (hostname `clock-vps`), проект в
  `/opt/diy-clock`. Активна служба `diy-clock-hook` (webhook, сборка, OTA). Старые
  `diy-clock-server` и `diy-clock-week` остановлены и выключены.
- **Старая служба API** `diy-clock-server` (`deploy/diy-clock-server.service`) больше не
  запускается; использовать RPi `diy-clock-pi.service` (раздел ниже). Порт `8080/tcp` на
  VPS для часов не нужен.
- **Часы** ходят по локальной сети на RPi `http://192.168.1.200:8080` (только HTTP, бинарный
  `/api/v2`); порт закрыт firewall'ом RPi для всех, кроме LAN `192.168.1.0/24`. Caddy на VPS
  обслуживает только `/hooks/dev` и `/ota/*` → `diy-clock-hook` (`:8099`).
- **Caddy** обслуживает только HTTPS для браузера и `/api/v1/status`:
  `https://clock.example.com` (`:443`) → `127.0.0.1:8080`. Блок — `deploy/Caddyfile`,
  установленная копия — `/etc/caddy/Caddyfile`. Порт 8080 Caddy не занимает.
- Домен `clock.example.com` указывает A-записью на `203.0.113.10`. Для публичного
  домена поправьте имя в `deploy/Caddyfile` и `/etc/caddy/Caddyfile`.
- Порт 18080 больше не используется; если появится, наружу его не открывать.
- **Не ломай чужое на VPS:** сайты Caddy `site1.example.com`, `site2.example.com`,
  службу `other-service`, docker-стек `other-stack`, контейнер `vpn-container`. Caddyfile не перезаписывай
  целиком — добавляй/меняй только свой блок.
- **Роутерные функции на VPS отключены:** в `server.conf` нет `@awg3pl` в `NET_CHECKS`,
  нет `REBOOT_TOKEN`, нет `OOKLA_*` (бинарника speedtest на VPS нет). NTP на VPS не поднимаем:
  часы берут время из `pool.ntp.org` (запасной вариант в прошивке).
- **Секреты** (`BILL_LOGIN`, `BILL_PASSWORD`) живут в `/etc/diy-clock/diy-clock.conf` на RPi
  (`root:diyclock`, `0640`) и в резервной копии `/root/diy-clock-backups/handover-20261227`;
  в git и в сообщения не попадают. Копия прежнего `/opt/diy-clock/server/server.conf` на VPS —
  только для отката.
- **OTA-конвейер (T-007, T-034):** push в `dev` → GitHub webhook
  `https://clock.example.com/hooks/dev` → служба `diy-clock-hook`
  (`deploy/hook_server.py`, `127.0.0.1:8099`, секрет `/etc/diy-clock/webhook.secret`) →
  `deploy/build-firmware.sh <ветка>`. Push в `dev` только собирает прошивку
  (артефакты в `/var/lib/diy-clock/builds/dev/artifact/`, OTA не запускается). Push в `main`
  собирает прошивку и атомарно публикует её в `/var/lib/diy-clock/firmware/` (`firmware.bin`,
  `espota.py`, `version`, `sha`) → RPi `ota-relay` таймером `diy-clock-ota.timer` раз в
  минуту забирает сборку по токену `/etc/diy-clock/ota.token` и шьёт
  `ESP8266-Clock-Display.lan:8266` через `espota.py` (`deploy/ota-update.sh`, состояние в
  `/var/lib/diy-clock-ota/sha`). Результаты всех автоматических сборок пишутся в корневой
  `BUILD.md` ветки `dev` служебным коммитом `[skip build]`. Пароль OTA не задан.
  Секреты и токены не коммитить и не выводить в чат/логи.
- **Root-команды на VPS в этом окружении** выполняются через постоянное SSH-соединение:
  `ssh -F ~/.ssh/config clock-vps` (ключ смонтирован, известный хост закреплён).
  Не отключай проверку ключа хоста и не создавай новых ключей без нужды.
- После изменения сервера или unit-файла: `systemctl restart diy-clock-server`.
  После изменения `deploy/Caddyfile`: синхронизируй блок в `/etc/caddy/Caddyfile`,
  `caddy validate --config /etc/caddy/Caddyfile`, `systemctl reload caddy`.
- **Проверка после деплоя (OTA/хук):**

```sh
systemctl status diy-clock-hook --no-pager
curl -s https://clock.example.com/ota/health
# API часов проверяется на RPi (см. раздел Raspberry Pi)
curl -fsS http://192.168.1.200:8080/api/v2/status
```

- **Проверка старого API VPS (выключен):** `systemctl status diy-clock-server` и
  `systemctl status diy-clock-week` должны показывать `inactive (dead)` и `disabled`.

- Часы после переезда нужно перешить: `SERVER_HOST "203.0.113.10"` (или
  `"clock.example.com"`) в `firmware/include/secrets.h`, затем
  `cd firmware && pio run -e ota -t upload` с компьютера владельца в домашней сети.
  Признак успеха — IP часов в `clients` в `/api/v1/status`.

Шпаргалка по переносу и эксплуатации сервера часов на VPS. Полная документация — в
[README.md](../README.md).

## Что где

| Что | Где |
| --- | --- |
| RPi (API часов) | `voice-assistant`, LAN `192.168.1.200`, Debian 13, aarch64 |
| Проект на RPi | `/opt/diy-clock-pi/server`, конфиг `/etc/diy-clock/diy-clock.conf` |
| Служба RPi | `diy-clock-pi.service` (`deploy/diy-clock-pi.service`), порт `192.168.1.200:8080` |
| Данные часов | `/var/lib/diy-clock` (`history.json`, `sources_cache.json`, `quotes*.txt`, `week.json`, `facts/`) |
| Логи RPi | `journalctl -u diy-clock-pi.service -n 50 --no-pager` |
| VPS | `203.0.113.10` (`clock-vps`), `/opt/diy-clock`; активна только `diy-clock-hook` |
| Старый API VPS | `diy-clock-server`, `diy-clock-week` — остановлены и выключены |
| OTA Caddy | `https://clock.example.com/hooks/dev` и `/ota/*` → `127.0.0.1:8099` |
| Резервные копии T-055 | VPS `/root/diy-clock-backups/handover-20261227`, RPi `/var/backups/diy-clock/handover-20261227` |

Почему так:

- **Часы ходят на порт 8080 напрямую.** Прошивка умеет только HTTP (`WiFiClient`,
  `SERVER_PORT` 8080), TLS в ней нет. Поэтому Caddy для часов не нужен: бэкенд слушает
  `0.0.0.0:8080`, порт открыт в ufw. В `/api/v1/status` в `clients` виден настоящий IP часов.
- **Браузер и `/api/v1/status` — по HTTPS** через Caddy на `:443` (Let's Encrypt), Caddy
  проксирует на `127.0.0.1:8080`. Чужие сайты `site1.example.com` и `site2.example.com`
  живут на том же Caddy и не затрагиваются.
- Домен `clock.example.com` должен резолвиться A-записью в IP VPS `203.0.113.10`.
  Замените имя в `deploy/Caddyfile` и `/etc/caddy/Caddyfile` на свой домен.
- Для часов надёжнее указывать IP `203.0.113.10` (не зависит от DNS), домен тоже подходит.

## Установка с нуля

Нужны root-доступ к VPS и логин с паролем от личного кабинета для `server.conf`.
В этом окружении root-команды идут через постоянное SSH-соединение (ключ и `known_hosts` закреплены):

```sh
ssh -F ~/.ssh/config clock-vps
```

### 1. Код

```sh
cd /opt
git clone --branch dev git@github.com:AsianMoscow/diy-clock.git
# или, если репозиторий уже есть:
cd /opt/diy-clock && git fetch origin && git switch dev && git pull --ff-only
```

Каталог и его файлы должны принадлежать пользователю `diyclock` — от него работает служба:

```sh
chown -R diyclock:diyclock /opt/diy-clock
```

### 2. venv и зависимости

```sh
cd /opt/diy-clock/server
sudo -u diyclock ./install.sh
```

`install.sh` создаёт `server/venv`, ставит `aiohttp` и, если нет `server.conf`, копирует его из
шаблона. Скрипт идемпотентен: повторный запуск обновляет зависимости.

### 3. `server/server.conf`

```sh
sudo -u diyclock vi /opt/diy-clock/server/server.conf
chmod 600 /opt/diy-clock/server/server.conf
```

Обязательные строки — логин и пароль личного кабинета (без них сервер не стартует):

```sh
BILL_LOGIN='ваш_логин'
BILL_PASSWORD='ваш_пароль'
```

Настройки VPS:

```sh
HOST=0.0.0.0
PORT=8080

# Internet checker без роутера и без туннеля @awg3pl: общие точки в одну строку через «;».
# ping от имени diyclock на VPS не работает (нет cap_net_raw), поэтому Cloudflare проверяется по HTTP.
NET_CHECKS='Интернет (Cloudflare)|http|https://1.1.1.1/generate_204;DNS|dns|ya.ru;Яндекс|http|https://ya.ru;Google|http|https://www.google.com/generate_204'
```

- `REBOOT_TOKEN` не задавать — кнопка перезагрузки на часах выключена (на VPS перезагружать нечего).
- `OOKLA_*` не задавать, `speedtest` на VPS не ставить — вкладка Speedtest покажет, что его нет.
- `LAT`/`LON` можно указать свои, иначе прогноз считается по координатам по умолчанию (как раньше).
- Секреты не коммитить и не вставлять в чат/логи.

### 4. Файрвол

На VPS включён ufw. Порт бэкенда нужно открыть явно, иначе часы снаружи не достучатся
(симптом — «Сервер недоступен» на часах, `clients` в статусе пуст):

```sh
ufw allow 8080/tcp
ufw status
```

Должны быть разрешены `22`, `80`, `443`, `8080` (tcp, v4 и v6). Порт 18080 больше не используется.

### 5. Служба systemd

```sh
cp /opt/diy-clock/deploy/diy-clock-server.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now diy-clock-server
systemctl status diy-clock-server --no-pager
journalctl -u diy-clock-server -n 50 --no-pager
curl -fsS http://127.0.0.1:8080/api/v1/status
```

Служба запускает `server/run.sh` от `diyclock`, сама перезапускается при падении, пишет только
внутри `server/` (`ProtectSystem=strict`, `ReadWritePaths=/opt/diy-clock/server`).
Исходник unit-файла — `deploy/diy-clock-server.service`; после его правки скопируй заново и сделай
`systemctl daemon-reload && systemctl restart diy-clock-server`.

### 6. Caddy: только HTTPS на 443

Caddy нужен для браузера и статуса по HTTPS. Блок из `deploy/Caddyfile` добавь в конец
`/etc/caddy/Caddyfile`, не трогая чужие сайты (`site1.example.com`, `site2.example.com`) и не
занимая порт 8080:

```sh
cat /opt/diy-clock/deploy/Caddyfile >> /etc/caddy/Caddyfile
caddy validate --config /etc/caddy/Caddyfile
systemctl reload caddy
```

Сертификат для `clock.example.com` Caddy получит сам (Let's Encrypt, HTTP-01).
Блок проксирует на `127.0.0.1:8080`. Если меняешь блок — правь и `deploy/Caddyfile`, и
соответствующую часть `/etc/caddy/Caddyfile`, затем снова `caddy validate` и `systemctl reload caddy`.
Не перезаписывай `/etc/caddy/Caddyfile` целиком.

### 7. Проверка

```sh
# локально на VPS
curl -fsS http://127.0.0.1:8080/api/v1/status

# снаружи — прямой адрес часов
curl -fsS http://203.0.113.10:8080/api/v1/status
curl -fsS http://203.0.113.10:8080/api/v1/clock | head -c 300

# снаружи — HTTPS для браузера и статуса
curl -fsS https://clock.example.com/api/v1/status
```

- В `status` должны быть версия сервера, аптайм, состояние источников (`balance`, `weather` и т.д.),
  а после перепрошивки часов — их IP в `clients`.
- Ошибка `balance` в `sources` — проверить `BILL_LOGIN`/`BILL_PASSWORD` и доступ к `bill.annex.pro`.
- `502` от Caddy — бэкенд не слушает `8080`: смотреть `systemctl status diy-clock-server` и
  `ss -tlnp | grep 8080`.
- Чужие сайты живы: `curl -I https://site2.example.com/`, `curl -I https://site1.example.com/`.

## Raspberry Pi: локальный API и данные

Raspberry Pi (`voice-assistant`, LAN `192.168.1.200`) — единственный владелец данных и
действий часов; VPS обслуживает только webhook, сборку и OTA-конвейер.

- **Служба:** `diy-clock-pi.service` (`deploy/diy-clock-pi.service`) запускает
  `server/pi_server.py` из `/opt/diy-clock-pi/server` от пользователя `diyclock`.
  Слушает LAN `192.168.1.200:8080` (часы в домашней сети) и loopback
  `127.0.0.1:18181` (для обратного SSH-туннеля VPS). Не путать с чужим
  `whisper-server` на `127.0.0.1:8080` — его не трогать.
- **Конфиг:** `/etc/diy-clock/diy-clock.conf` (`root:diyclock`, `0640`, не в git):
  `HOST=192.168.1.200`, `PORT=8080`, `DATA_DIR=/var/lib/diy-clock`,
  `LEGACY_HOST=127.0.0.1`, `LEGACY_PORT=18181`. Секреты не выводить в логи.
- **Данные:** `/var/lib/diy-clock` (`diyclock:diyclock`, `0750`): `history.json`,
  `sources_cache.json`, `quotes.txt`, `quotes-guberman.txt`, `week.json`, `facts/`.
  Недельный сборщик работает внутри процесса API RPi (один писатель), запись
  атомарная; ошибка источника сохраняет последний успешный кэш.
- **Сеть:** статический адрес `192.168.1.200/24`, шлюз `192.168.1.1` настроен
  через NetworkManager. Порт 8080 закрыт для всех, кроме loopback и LAN
  `192.168.1.0/24`, отдельной nftables-таблицей `inet diy_clock`
  (`deploy/diy-clock-firewall.nft`, служба `diy-clock-firewall.service`); чужие
  правила, Docker и `diy-clock-ota.timer` не затрагиваются.
- **Время:** `chrony` (вместо `systemd-timesyncd`), `/etc/chrony/conf.d/diy-clock.conf`
  разрешает NTP только LAN `192.168.1.0/24`; UDP 123 в firewall открыт только LAN
  и loopback. Часы получают время с `NTP_PRIMARY SERVER_HOST` — адреса RPi.
- **Скорость:** официальный Ookla CLI 1.2.0 установлен в `/usr/bin/speedtest`,
  работают быстрый тест (`/api/v2/speed`) и `/api/v2/ookla`; службе задан
  `HOME=/var/lib/diy-clock`.
- **Перезагрузка:** RPi не роутер, `REBOOT_TOKEN` в конфиге RPi пуст;
  `POST /api/v2/reboot` отвечает `403 DISABLED`. Не включать локальный `reboot`.
- **Проверка:** `curl -fsS http://192.168.1.200:8080/api/v2/status`,
  `systemctl status diy-clock-pi.service --no-pager`,
  `journalctl -u diy-clock-pi.service -n 50 --no-pager`,
  `chronyc tracking`, `sudo /usr/sbin/nft list table inet diy_clock`.
- **Маршруты:** RPi обслуживает только `/api/v2`, `/weather` и `/losses`;
  JSON-маршруты `/api/v1` на RPi отключены (`pi_server.build_app` собирает приложение
  через `server.make_app(legacy_json=False)`), запрос `/api/v1/clock` отвечает 404.
  Старые `/api/v1` VPS недоступны: службы `diy-clock-server` и `diy-clock-week`
  остановлены и выключены.
- **Старая служба** `diy-clock-pi-sources.service` выключена и заменена на
  `diy-clock-pi.service`. Обратный туннель `rpi-reverse-tunnel.service` оставлен
  для доступа к RPi (`:2222`) и loopback `:18181`; порт 8080 в интернет не публикуется.
- **Итоговая память прошивки 4.9.27–4.9.29:** `usb` RAM 70 292/81 920 Б (85,8 %),
  Flash 956 649/1 044 464 Б (91,6 %); `display_test` RAM 29 608, Flash 327 815;
  `touch_cal` RAM 28 692, Flash 327 239. Для сравнения 4.9.3-dev `usb`: RAM 68 248,
  Flash 973 205 (RAM +2 044 Б, Flash −16 556 Б).

## Перепрошивка часов на VPS

Делается с компьютера владельца в домашней сети (часы в ней же, OTA идёт на `192.168.10.64`):

1. В `firmware/include/secrets.h` (не в git) заменить адрес сервера:

   ```c
   #define SERVER_HOST "203.0.113.10"
   ```

   Вместо IP можно указать `"clock.example.com"`. `SERVER_PORT` в
   `firmware/include/config.h` остаётся `8080` — это прямой HTTP-порт бэкенда на VPS.
2. Собрать и прошить по воздуху:

   ```powershell
   cd firmware
   pio run -e ota -t upload
   ```

3. Проверить, что часы дошли: в `https://clock.example.com/api/v1/status` в разделе
   `clients` появится IP часов с `agent: "DIYClock/..."`, а на часах пропадёт «Сервер недоступен».
   Если часы так и пишут «Сервер недоступен», сначала проверь, что порт открыт снаружи:
   `curl -m 5 http://203.0.113.10:8080/api/v1/status` с ноутбука, и что часы действительно
   перешиты (в `clients` пусто — значит, запросы не доходят).

NTP: на роутере время часам раздавал роутер; на VPS NTP-сервер не поднимается (сейчас
NTP для часов раздаёт RPi через `chrony`, см. раздел выше), запасной сервер —
`pool.ntp.org` (см. `NTP_FALLBACK` в `firmware/include/config.h`).

## OTA-конвейер: GitHub → VPS → RPi → часы

Историческая процедура: для проверки интерфейса `3.9.15-test` прошивка собиралась в отдельном рабочем каталоге
ветки `test` и передаётся на часы вручную через `espota.py` на RPi под той же блокировкой
`/var/lib/diy-clock-ota/lock`. Артефакты `dev` на VPS и метку `sha` на RPi не меняем.
Версию часов после перезагрузки смотрим в `clients` на `/api/v1/status`: ожидается
`DIYClock/3.9.15-test`. Следующая новая сборка из `dev` автоматически заменит тестовую.

### Недельная сводка (T-012, историческая служба VPS — выключена)

Служба `diy-clock-week` на VPS остановлена и выключена; сводку отдаёт RPi
(`/api/v2/week`, сборщик внутри `diy-clock-pi.service`). Раздел оставлен для отката. Работает из копии `test`, не обновляется
вебхуком `dev`. После объединения веток исходник доступен в `dev`. Из корня проекта
от root (Python 3.10+, python3-venv, tzdata):

```sh
install -d /opt/diy-clock-week
python3 -m venv /opt/diy-clock-week/venv
/opt/diy-clock-week/venv/bin/pip install aiohttp
install -m 644 server/week.py /opt/diy-clock-week/
install -m 644 deploy/diy-clock-week.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable diy-clock-week
systemctl restart diy-clock-week
ufw allow 8098/tcp comment diy-clock-week
curl -fsS http://127.0.0.1:8098/api/v1/week
```

`days` — семь записей `date`, `n` (прирост), `i` (значок), `t` (°C); отсутствующие
поля пропускаются. Кэш `/var/lib/diy-clock-week/week.json` сохраняется при перезапуске.
Обновление при старте, каждый час и при смене даты по Киеву. При сбое источника
используются сохранённые значения той же даты. Логи: `journalctl -u diy-clock-week`.
При снятии службы: `systemctl disable --now diy-clock-week`, `ufw delete allow 8098/tcp`.

По push в `dev` или `main`:

1. GitHub шлёт webhook на `https://clock.example.com/hooks/dev`.
2. Служба `diy-clock-hook` (`deploy/hook_server.py`, `deploy/diy-clock-hook.service`,
   `127.0.0.1:8099`) проверяет подпись `X-Hub-Signature-256` секретом из
   `/etc/diy-clock/webhook.secret`, различает `refs/heads/dev` и `refs/heads/main`, `ping` и
   чужие ветки игнорирует. На push в `dev` запускает `deploy/build-firmware.sh dev`, на push в
   `main` — `deploy/build-firmware.sh main` в фоне (одна сборка за раз, очередь по веткам).
   Служебные коммиты `BUILD.md` с меткой `[skip build]` пропускаются.
3. Сборка на VPS (x86_64) идёт в отдельной рабочей копии ветки
   `/var/lib/diy-clock/builds/<ветка>/src` (production-репозиторий не меняется), с
   `firmware/include/secrets.h` из `/opt/diy-clock/firmware/include/secrets.h`.
   `dev` сохраняет артефакты в `/var/lib/diy-clock/builds/dev/artifact/` и не трогает OTA.
   `main` после проверки SHA/версии атомарно публикует артефакты в `/var/lib/diy-clock/firmware/`:
   `firmware.bin`, `espota.py`, `version`, `sha` (sha — последним). Если во время `pio run`
   дерево изменилось, сборка не публикуется и считается ошибкой. Лог PlatformIO —
   `/var/lib/diy-clock/pio-dev.log` или `/var/lib/diy-clock/pio-main.log`, журнал хаба —
   `/var/lib/diy-clock/hook.log`. Результат строкой дописывается в `BUILD.md` (коммит в `dev`
   с `[skip build]`).
4. RPi `ota-relay` (aarch64, PlatformIO не нужен) раз в минуту таймером
   `diy-clock-ota.timer` запускает `/opt/diy-clock-ota/ota-update.sh`: запрашивает `/ota/latest`
   с токеном `/etc/diy-clock/ota.token`, при новом SHA скачивает `firmware.bin` и `espota.py`
   и шьёт `ESP8266-Clock-Display.lan:8266`. Успешный SHA пишется в `/var/lib/diy-clock-ota/sha`,
   повторно та же сборка не шьётся. Журнал: `journalctl -u diy-clock-ota.service`,
   лог espota: `/var/lib/diy-clock-ota/ota.log`. В `/var/lib/diy-clock/firmware/` попадают
   только сборки `main`, поэтому `dev` не прошивает часы автоматически.

Секреты (вне git, в чат и логи не выводить):

| Файл | Где | Права | Назначение |
| --- | --- | --- | --- |
| `/etc/diy-clock/webhook.secret` | VPS | `diyclock` 600 | подпись webhook GitHub |
| `/etc/diy-clock/ota.token` | VPS | `diyclock` 600 | токен `X-OTA-Token` для `/ota/*` |
| `/etc/diy-clock/ota.token` | RPi | `root:asian` 640 | тот же токен для `ota-update.sh` |
| `firmware/include/secrets.h` | VPS | `root` 644 | Wi-Fi и `SERVER_HOST` для сборки |

Маршруты Caddy в блоке `clock.example.com`: `/hooks/dev` и `/ota/*` →
`127.0.0.1:8099`, остальное → `127.0.0.1:8080`. `/ota/health` открыт без токена;
`/ota/latest`, `/ota/firmware.bin`, `/ota/espota.py` требуют заголовок `X-OTA-Token`.

Webhook в GitHub: Settings → Webhooks → Add webhook. Payload URL
`https://clock.example.com/hooks/dev`, Content type `application/json`, Secret —
как в `/etc/diy-clock/webhook.secret`, события «Just the push event», Active. После сохранения
в Recent Deliveries должен быть ответ 200.

Проверка и ручной запуск:

```sh
# собрать ветку dev (без OTA) или main (с публикацией для OTA) вручную
/opt/diy-clock/deploy/build-firmware.sh dev
/opt/diy-clock/deploy/build-firmware.sh main
# состояние хаба и последней сборки
curl -s https://clock.example.com/ota/health
# что видят часы (версия клиента)
curl -s https://clock.example.com/api/v1/status
```

На RPi:

```sh
systemctl list-timers diy-clock-ota.timer
systemctl status diy-clock-ota.service --no-pager
sudo journalctl -u diy-clock-ota.service -n 20 --no-pager
cat /var/lib/diy-clock-ota/sha
```

Ограничения и заметки:

- Пароль OTA не задан (решение владельца): любой в сети часов может залить прошивку.
  `upload_flags = --auth=…` в `platformio.ini` включается вместе с `OTA_PASSWORD` в `secrets.h`.
- Сборка идёт из ветки `dev`; `main` в конвейер не попадает.
- Если сборка упала (нет `secrets.h`, ошибка компиляции), старая сборка в
  `/var/lib/diy-clock/firmware/` остаётся, RPi её повторно не шьёт (SHA тот же).
- `deploy/hook_server.py` использует venv бэкенда (`server/venv`, aiohttp).

## Обновление сервера

API часов обновляется на RPi: скопировать изменённые файлы `server/` в
`/opt/diy-clock-pi/server` и выполнить `sudo systemctl restart diy-clock-pi.service`.
На VPS обновляется только инфраструктура webhook/сборки/OTA (`diy-clock-hook`):

```sh
cd /opt/diy-clock
git switch dev && git pull --ff-only
# если менялся deploy/hook_server.py или unit hook:
systemctl restart diy-clock-hook
```

Старый API VPS (`diy-clock-server`) больше не запускается.

Автообновление `update.sh` и cron с роутера на VPS не переносятся: сервер обновляется вручную
после `git push origin dev`. `server.py` берёт версию из git-тегов (перед проверкой можно сделать
`git fetch --tags`).

## Что отключено на VPS

| Функция на роутере | На VPS |
| --- | --- |
| Точки `@awg3pl` (туннель AWG) | Нет в `NET_CHECKS`; проверяются только общие точки |
| Кнопка «Перезагрузить» с часов | Выключена: `REBOOT_TOKEN` не задан |
| Speedtest by Ookla | Не установлен: вкладка сообщает, что `speedtest` нет |
| Тест скорости «Быстрый» (`SPEED_URL`) | Работает: качает файл сам VPS, если кнопку нажать |
| NTP для часов | Не поднимается; используется `NTP_FALLBACK` (`pool.ntp.org`) |
| `update.sh` и cron-сторож | Не используются; обновление вручную и systemd `Restart=on-failure` |

## Если что-то пошло не так

| Симптом | Что смотреть |
| --- | --- |
| Служба не стартует | `journalctl -u diy-clock-server -n 50 --no-pager`; чаще всего пустые `BILL_LOGIN`/`BILL_PASSWORD` или неверный `HOST`/`PORT` |
| Часы пишут «Сервер недоступен» | `ufw status` (должен быть открыт `8080/tcp`), `ss -tlnp \| grep 8080`, `SERVER_HOST`/`SERVER_PORT` в `secrets.h`, перешиты ли часы; снаружи — `curl -m 5 http://203.0.113.10:8080/api/v1/status` |
| `clients` в статусе пуст | Запросы от часов не доходят: порт закрыт, часы не перешиты или ходят на старый адрес |
| `502` от Caddy на HTTPS | Бэкенд не слушает `127.0.0.1:8080`: `systemctl status diy-clock-server`, `ss -tlnp \| grep 8080` |
| Нет сертификата / ошибка ACME | `journalctl -u caddy -n 50 --no-pager`; проверить, что домен резолвится в IP VPS и порт 80/443 доступен из интернета |
| Пропал чужой сайт | Проверить `/etc/caddy/Caddyfile` (не затёрт ли блок `site1`/`other-service`), `caddy validate`, `systemctl reload caddy` |
| Не собирается баланс | `sources.balance.error` в `/api/v1/status`, логин/пароль, доступность `bill.annex.pro` с VPS |

## Откат

Полный откат переключения T-055: прошить на часы резервную копию Flash
`~/.local/state/diy-clock-backup/before-switch-4.9.26-20261227-015346.bin` на RPi
(`esptool --port /dev/ttyUSB0 --baud 460800 write_flash 0x0 <файл>`), затем при
необходимости включить старые службы VPS `diy-clock-server` и `diy-clock-week` и
восстановить данные/конфиг из резервных копий `handover-20261227`. Актуальные
резервные копии: VPS `/root/diy-clock-backups/handover-20261227`, RPi
`/var/backups/diy-clock/handover-20261227`.

Исторический быстрый откат кода VPS — вернуть предыдущий коммит в `dev` и перезапустить службу:

```sh
cd /opt/diy-clock
git log --oneline -5
git revert <плохой-коммит>
systemctl restart diy-clock-server
```

Полный откат на роутер: поднять сервер вручную по разделу «Сервер на роутере с нуля» в
[SERVER.md](SERVER.md#сервер-на-роутере-с-нуля), вернуть `SERVER_HOST` в `secrets.h` на `192.168.10.10` и перепрошить часы.
Блок Caddy при этом можно оставить или убрать из `/etc/caddy/Caddyfile` (с `caddy validate` и
`systemctl reload caddy`).
