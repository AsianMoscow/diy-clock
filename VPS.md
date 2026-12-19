# Сервер часов на VPS

Шпаргалка по переносу и эксплуатации сервера часов на VPS. Короткая переустановка на роутере —
в [REINSTALL.md](REINSTALL.md), полная документация — в [README.md](README.md).

## Что где

| Что | Где |
| --- | --- |
| VPS | `195.181.210.161` (hostname `fix-vpn`), Debian/Ubuntu, Python 3.12 |
| Проект на VPS | `/opt/projects/diy-clock` (ветка `dev`) |
| Служба | `diy-clock-server` (`deploy/diy-clock-server.service`) |
| Бэкенд слушает | `0.0.0.0:8080` — напрямую, без прокси (часы ходят на `http://195.181.210.161:8080`) |
| HTTPS для браузера | `https://clock.195-181-210-161.sslip.io` (`:443`, Caddy → `127.0.0.1:8080`) |
| Файрвол | ufw: открыты `22`, `80`, `443`, `8080` |
| Конфиг с секретами | `/opt/projects/diy-clock/server/server.conf` (`chmod 600`, не в git) |
| Данные | `server/history.json`, `server/sources_cache.json`, `server/facts/` (не в git) |
| Логи | `journalctl -u diy-clock-server -n 50 --no-pager` |
| Caddy | `/etc/caddy/Caddyfile`, блок проекта — `deploy/Caddyfile` |

Почему так:

- **Часы ходят на порт 8080 напрямую.** Прошивка умеет только HTTP (`WiFiClient`,
  `SERVER_PORT` 8080), TLS в ней нет. Поэтому Caddy для часов не нужен: бэкенд слушает
  `0.0.0.0:8080`, порт открыт в ufw. В `/api/v1/status` в `clients` виден настоящий IP часов.
- **Браузер и `/api/v1/status` — по HTTPS** через Caddy на `:443` (Let's Encrypt), Caddy
  проксирует на `127.0.0.1:8080`. Чужие сайты `cz1.big-black.store` и `5ka.big-black.store`
  живут на том же Caddy и не затрагиваются.
- Домен `clock.195-181-210-161.sslip.io` резолвится в IP VPS через публичный wildcard-DNS
  `sslip.io`, настраивать DNS не нужно. Если появится свой домен — добавить A-запись на
  `195.181.210.161` и заменить имя в `deploy/Caddyfile` и `/etc/caddy/Caddyfile`.
- Для часов надёжнее указывать IP `195.181.210.161` (не зависит от DNS), домен тоже подходит.

## Установка с нуля

Нужны root-доступ к VPS и логин с паролем от личного кабинета для `server.conf`.
В этом окружении root-команды идут через постоянное SSH-соединение (ключ и `known_hosts` закреплены):

```sh
ssh -F /tmp/opencode/5ka_ssh_config 5ka-vps
```

### 1. Код

```sh
cd /opt/projects
git clone --branch dev git@github.com:AsianMoscow/diy-clock.git
# или, если репозиторий уже есть:
cd /opt/projects/diy-clock && git fetch origin && git switch dev && git pull --ff-only
```

Каталог и его файлы должны принадлежать пользователю `opencode` — от него работает служба:

```sh
chown -R opencode:opencode /opt/projects/diy-clock
```

### 2. venv и зависимости

```sh
cd /opt/projects/diy-clock/server
sudo -u opencode ./install.sh
```

`install.sh` создаёт `server/venv`, ставит `aiohttp` и, если нет `server.conf`, копирует его из
шаблона. Скрипт идемпотентен: повторный запуск обновляет зависимости.

### 3. `server/server.conf`

```sh
sudo -u opencode vi /opt/projects/diy-clock/server/server.conf
chmod 600 /opt/projects/diy-clock/server/server.conf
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
# ping от имени opencode на VPS не работает (нет cap_net_raw), поэтому Cloudflare проверяется по HTTP.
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
cp /opt/projects/diy-clock/deploy/diy-clock-server.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now diy-clock-server
systemctl status diy-clock-server --no-pager
journalctl -u diy-clock-server -n 50 --no-pager
curl -fsS http://127.0.0.1:8080/api/v1/status
```

Служба запускает `server/run.sh` от `opencode`, сама перезапускается при падении, пишет только
внутри `server/` (`ProtectSystem=strict`, `ReadWritePaths=/opt/projects/diy-clock/server`).
Исходник unit-файла — `deploy/diy-clock-server.service`; после его правки скопируй заново и сделай
`systemctl daemon-reload && systemctl restart diy-clock-server`.

### 6. Caddy: только HTTPS на 443

Caddy нужен для браузера и статуса по HTTPS. Блок из `deploy/Caddyfile` добавь в конец
`/etc/caddy/Caddyfile`, не трогая чужие сайты (`cz1.big-black.store`, `5ka.big-black.store`) и не
занимая порт 8080:

```sh
cat /opt/projects/diy-clock/deploy/Caddyfile >> /etc/caddy/Caddyfile
caddy validate --config /etc/caddy/Caddyfile
systemctl reload caddy
```

Сертификат для `clock.195-181-210-161.sslip.io` Caddy получит сам (Let's Encrypt, HTTP-01).
Блок проксирует на `127.0.0.1:8080`. Если меняешь блок — правь и `deploy/Caddyfile`, и
соответствующую часть `/etc/caddy/Caddyfile`, затем снова `caddy validate` и `systemctl reload caddy`.
Не перезаписывай `/etc/caddy/Caddyfile` целиком.

### 7. Проверка

```sh
# локально на VPS
curl -fsS http://127.0.0.1:8080/api/v1/status

# снаружи — прямой адрес часов
curl -fsS http://195.181.210.161:8080/api/v1/status
curl -fsS http://195.181.210.161:8080/api/v1/clock | head -c 300

# снаружи — HTTPS для браузера и статуса
curl -fsS https://clock.195-181-210-161.sslip.io/api/v1/status
```

- В `status` должны быть версия сервера, аптайм, состояние источников (`balance`, `weather` и т.д.),
  а после перепрошивки часов — их IP в `clients`.
- Ошибка `balance` в `sources` — проверить `BILL_LOGIN`/`BILL_PASSWORD` и доступ к `bill.annex.pro`.
- `502` от Caddy — бэкенд не слушает `8080`: смотреть `systemctl status diy-clock-server` и
  `ss -tlnp | grep 8080`.
- Чужие сайты живы: `curl -I https://5ka.big-black.store/`, `curl -I https://cz1.big-black.store/`.

## Перепрошивка часов на VPS

Делается с компьютера владельца в домашней сети (часы в ней же, OTA идёт на `192.168.10.64`):

1. В `firmware/include/secrets.h` (не в git) заменить адрес сервера:

   ```c
   #define SERVER_HOST "195.181.210.161"
   ```

   Вместо IP можно указать `"clock.195-181-210-161.sslip.io"`. `SERVER_PORT` в
   `firmware/include/config.h` остаётся `8080` — это прямой HTTP-порт бэкенда на VPS.
2. Собрать и прошить по воздуху:

   ```powershell
   cd firmware
   pio run -e ota -t upload
   ```

3. Проверить, что часы дошли: в `https://clock.195-181-210-161.sslip.io/api/v1/status` в разделе
   `clients` появится IP часов с `agent: "DIYClock/..."`, а на часах пропадёт «Сервер недоступен».
   Если часы так и пишут «Сервер недоступен», сначала проверь, что порт открыт снаружи:
   `curl -m 5 http://195.181.210.161:8080/api/v1/status` с ноутбука, и что часы действительно
   перешиты (в `clients` пусто — значит, запросы не доходят).

NTP: на роутере время часам раздавал роутер; на VPS NTP-сервер не поднимается, прошивка
использует запасной `pool.ntp.org` (см. `NTP_FALLBACK` в `firmware/include/config.h`).

## Обновление сервера

```sh
cd /opt/projects/diy-clock
git switch dev && git pull --ff-only
# если менялся requirements.txt:
sudo -u opencode server/install.sh
# если менялся server/ или unit-файл:
systemctl restart diy-clock-server
```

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
| Часы пишут «Сервер недоступен» | `ufw status` (должен быть открыт `8080/tcp`), `ss -tlnp \| grep 8080`, `SERVER_HOST`/`SERVER_PORT` в `secrets.h`, перешиты ли часы; снаружи — `curl -m 5 http://195.181.210.161:8080/api/v1/status` |
| `clients` в статусе пуст | Запросы от часов не доходят: порт закрыт, часы не перешиты или ходят на старый адрес |
| `502` от Caddy на HTTPS | Бэкенд не слушает `127.0.0.1:8080`: `systemctl status diy-clock-server`, `ss -tlnp \| grep 8080` |
| Нет сертификата / ошибка ACME | `journalctl -u caddy -n 50 --no-pager`; проверить, что домен резолвится в IP VPS и порт 80/443 доступен из интернета |
| Пропал чужой сайт | Проверить `/etc/caddy/Caddyfile` (не затёрт ли блок `cz1`/`5ka`), `caddy validate`, `systemctl reload caddy` |
| Не собирается баланс | `sources.balance.error` в `/api/v1/status`, логин/пароль, доступность `bill.annex.pro` с VPS |

## Откат

Быстрый откат кода — вернуть предыдущий коммит в `dev` и перезапустить службу:

```sh
cd /opt/projects/diy-clock
git log --oneline -5
git revert <плохой-коммит>
systemctl restart diy-clock-server
```

Полный откат на роутер: поднять сервер по [REINSTALL.md](REINSTALL.md), вернуть `SERVER_HOST`
в `secrets.h` на `192.168.10.10` и перепрошить часы. Блок Caddy при этом можно оставить или убрать
из `/etc/caddy/Caddyfile` (с `caddy validate` и `systemctl reload caddy`).
