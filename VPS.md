# Сервер часов на VPS

Шпаргалка по переносу и эксплуатации сервера часов на VPS. Короткая переустановка на роутере —
в [REINSTALL.md](REINSTALL.md), полная документация — в [README.md](README.md).

## Что где

| Что | Где |
| --- | --- |
| VPS | `195.181.210.161` (hostname `fix-vpn`), Debian/Ubuntu, Python 3.12 |
| Проект на VPS | `/opt/projects/diy-clock` (ветка `dev`) |
| Служба | `diy-clock-server` (`deploy/diy-clock-server.service`) |
| Бэкенд слушает | `127.0.0.1:18080` (только localhost) |
| Наружу | Caddy: `https://clock.195-181-210-161.sslip.io` (`:443`) и `http://clock.195-181-210-161.sslip.io:8080` (для часов) |
| Конфиг с секретами | `/opt/projects/diy-clock/server/server.conf` (`chmod 600`, не в git) |
| Данные | `server/history.json`, `server/sources_cache.json`, `server/facts/` (не в git) |
| Логи | `journalctl -u diy-clock-server -n 50 --no-pager` |
| Caddy | `/etc/caddy/Caddyfile`, блок проекта — `deploy/Caddyfile` |

Почему два входа: прошивка часов умеет только HTTP (`WiFiClient`, `SERVER_PORT` 8080), TLS в ней
нет. Поэтому часы ходят на `http://<домен>:8080`, а браузер и `/api/v1/status` — на HTTPS `:443`.
Оба входа Caddy проксирует на один бэкенд `127.0.0.1:18080`; наружу сам бэкенд не открыт.

Домен `clock.195-181-210-161.sslip.io` резолвится в IP VPS через публичный wildcard-DNS `sslip.io`,
настраивать DNS не нужно. Если появится свой домен — добавить A-запись на `195.181.210.161` и
заменить имя в `deploy/Caddyfile`, `firmware/include/secrets.h` и `/etc/caddy/Caddyfile`.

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
HOST=127.0.0.1
PORT=18080

# Internet checker без роутера и без туннеля @awg3pl: общие точки в одну строку через «;».
# ping от имени opencode на VPS не работает (нет cap_net_raw), поэтому Cloudflare проверяется по HTTP.
NET_CHECKS='Интернет (Cloudflare)|http|https://1.1.1.1/generate_204;DNS|dns|ya.ru;Яндекс|http|https://ya.ru;Google|http|https://www.google.com/generate_204'
```

- `REBOOT_TOKEN` не задавать — кнопка перезагрузки на часах выключена (на VPS перезагружать нечего).
- `OOKLA_*` не задавать, `speedtest` на VPS не ставить — вкладка Speedtest покажет, что его нет.
- `LAT`/`LON` можно указать свои, иначе прогноз считается по координатам по умолчанию (как раньше).
- Секреты не коммитить и не вставлять в чат/логи.

### 4. Служба systemd

```sh
cp /opt/projects/diy-clock/deploy/diy-clock-server.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now diy-clock-server
systemctl status diy-clock-server --no-pager
journalctl -u diy-clock-server -n 50 --no-pager
curl -fsS http://127.0.0.1:18080/api/v1/status
```

Служба запускает `server/run.sh` от `opencode`, сама перезапускается при падении, пишет только
внутри `server/` (`ProtectSystem=strict`, `ReadWritePaths=/opt/projects/diy-clock/server`).
Исходник unit-файла — `deploy/diy-clock-server.service`; после его правки скопируй заново и сделай
`systemctl daemon-reload && systemctl restart diy-clock-server`.

### 5. Caddy: HTTPS и HTTP :8080

Блок из `deploy/Caddyfile` добавь в конец `/etc/caddy/Caddyfile`, не трогая чужие сайты
(`cz1.big-black.store`, `5ka.big-black.store`):

```sh
cat /opt/projects/diy-clock/deploy/Caddyfile >> /etc/caddy/Caddyfile
caddy validate --config /etc/caddy/Caddyfile
systemctl reload caddy
```

Порты 80 и 443 уже заняты Caddy. Сертификат для `clock.195-181-210-161.sslip.io` Caddy получит
сам (Let's Encrypt, HTTP-01/TLS-ALPN-01). Если меняешь блок — правь и `deploy/Caddyfile`, и
соответствующую часть `/etc/caddy/Caddyfile`, затем снова `caddy validate` и `systemctl reload caddy`.
Не перезаписывай `/etc/caddy/Caddyfile` целиком.

### 6. Проверка

```sh
curl -fsS https://clock.195-181-210-161.sslip.io/api/v1/status
curl -fsS http://clock.195-181-210-161.sslip.io:8080/api/v1/status
curl -fsS https://clock.195-181-210-161.sslip.io/api/v1/clock | head -c 300
```

- В `status` должны быть версия сервера, аптайм, состояние источников (`balance`, `weather` и т.д.).
- Ошибка `balance` в `sources` — проверить `BILL_LOGIN`/`BILL_PASSWORD` и доступ к `bill.annex.pro`.
- Чужие сайты живы: `curl -I https://5ka.big-black.store/`, `curl -I https://cz1.big-black.store/`.

Часы продолжают стучаться на старый адрес, пока не перешиты (см. ниже). Чтобы не открывать
HTTP-порт 8080 всему интернету навсегда, после перехода часов можно закрыть его файрволом или
перевести прошивку на HTTPS (в прошивке TLS пока нет).

## Перепрошивка часов на VPS

Делается с компьютера владельца в домашней сети (часы в ней же, OTA идёт на `192.168.10.64`):

1. В `firmware/include/secrets.h` (не в git) заменить адрес сервера:

   ```c
   #define SERVER_HOST "clock.195-181-210-161.sslip.io"
   ```

   `SERVER_PORT` в `firmware/include/config.h` остаётся `8080` — это HTTP-вход Caddy для часов.
2. Собрать и прошить по воздуху:

   ```powershell
   cd firmware
   pio run -e ota -t upload
   ```

3. Проверить, что часы дошли: в `https://clock.195-181-210-161.sslip.io/api/v1/status` в разделе
   `clients` появится IP часов с `agent: "DIYClock/..."`, а на часах пропадёт «Сервер недоступен».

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
| `502` от Caddy | Бэкенд не слушает `127.0.0.1:18080`: `systemctl status diy-clock-server`, `ss -tlnp \| grep 18080` |
| Нет сертификата / ошибка ACME | `journalctl -u caddy -n 50 --no-pager`; проверить, что домен резолвится в IP VPS и порт 80/443 доступен из интернета |
| Часы пишут «Сервер недоступен» | Адрес в `secrets.h`, перепрошиты ли часы, открыт ли `:8080`: `curl http://clock.195-181-210-161.sslip.io:8080/api/v1/status` |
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
