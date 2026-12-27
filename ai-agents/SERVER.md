# Сервер и API

### Необязательный сборщик RPi (T-049)

`server/pi_sources.py` использует те же адаптеры погоды и потерь и слушает только
`127.0.0.1:18181` на RPi. Установка: отдельный каталог `/opt/diy-clock-pi/server`
с `server.py` и `pi_sources.py`, виртуальное окружение `/opt/diy-clock-pi/venv`
с зависимостями из `server/requirements.txt`, системный пользователь `diyclock`,
шаблон `deploy/diy-clock-pi-sources.service`. Координаты LAT/LON задаются в
`/etc/diy-clock/pi-sources.conf` на RPi и должны совпадать с серверными.
На VPS в `server.conf` задаётся `PI_SOURCE_URL=http://127.0.0.1:18181`;
нужен постоянный SSH-туннель с VPS loopback:18181 на RPi loopback:18181.
На существующем обратном туннеле RPi можно добавить второй `-R` с этими адресами,
не меняя SSH-порт и ключи. Оба порта должны оставаться закрытыми извне.
При отказе RPi сохраняется последний успешный кэш, `sources` сообщает об ошибке.
Без `PI_SOURCE_URL` используются прежние прямые источники.

- Сервер в фоне собирает данные (баланс биллинга, погода Open-Meteo, курсы ЦБ, товары, крипта,
  потери) и отдаёт их часам из кэша: `GET /api/v1/clock`. Полный список эндпоинтов — в шапке
  `server/server.py`.
- Часы шлют показания датчиков на сервер (`POST /api/v1/sensors`), сервер хранит историю для
  графиков до 35 суток в `history.json` (формат v2; старый плоский файл переносится при загрузке).
  Пропуски минут допустимы: интервал усредняется по имеющимся измерениям, пустой даёт `null`.

Локальный запуск сервера:

```sh
cd server
./install.sh      # создаёт venv и server.conf из шаблона
./run.sh          # читает server.conf и слушает HOST:PORT
```

## Сервер на роутере с нуля

> **Сейчас production — VPS `203.0.113.10`.** Установка, обновление и проверка на VPS описаны
> в [VPS.md](VPS.md). Раздел ниже оставлен на случай возврата на роутер или если роутер снова
> понадобится как запасной сервер.

Делается один раз (OpenWrt 24.x, роутер 192.168.10.10).

1. **Пакеты:**

   ```sh
   opkg update
   opkg install python3-light python3-venv python3-pip git git-http ca-bundle curl
   git config --global core.pager cat
   git config --global credential.helper store
   ```

2. **Токен для чтения репозитория.** GitHub → Settings → Developer settings → Fine-grained tokens →
   Generate: Repository access — только `diy-clock`, Permissions → Contents — **Read-only**.

3. **Только папка `server` из репозитория** (на запрос пароля — вставить токен; он запомнится):

   ```sh
   cd /root
   git clone --filter=blob:none --sparse -b dev https://AsianMoscow@github.com/AsianMoscow/diy-clock.git
   cd diy-clock
   git sparse-checkout set server
   ```

4. **Настройки и окружение:**

   ```sh
   cd /opt/diy-clock/server
   cp server.conf.example server.conf && chmod 600 server.conf
   vi server.conf          # BILL_LOGIN, BILL_PASSWORD, HOST=192.168.10.10, PORT=8080
   ./install.sh            # venv + aiohttp
   ./run.sh                # проверка вручную, выход — Ctrl+C
   ```

   `server.conf` и `history.json` живут только на роутере и в git не попадают.

5. **Автозапуск** — System → Startup → Local Startup, строка перед `exit 0`:

   ```sh
   /opt/diy-clock/server/run.sh >/tmp/clock-server.log 2>&1 &
   ```

6. **Обновление вручную** (автообновление `update.sh` удалено из репозитория):

   ```sh
   cd /opt/diy-clock && git pull --ff-only
   # затем перезапустить server/run.sh (см. шаг 5)
   ```

7. **Вход на роутер с компьютера без пароля**, в PowerShell:

   ```powershell
   ssh-keygen -t ed25519
   type $env:USERPROFILE\.ssh\id_ed25519.pub | ssh root@192.168.10.10 "cat >> /etc/dropbear/authorized_keys"
   ```

8. **Пережить обновление прошивки роутера** — System → Backup / Flash Firmware → Configuration:
   добавить `/opt/diy-clock/`.

9. **NTP-сервер на роутере для часов** (часы берут время с роутера, даже без интернета):

   ```sh
   uci set system.ntp.enable_server='1' && uci commit system && /etc/init.d/sysntpd restart
   ```

`run.sh` читает `server.conf` рядом со скриптом (другой путь — переменная `CLOCK_SERVER_CONF`)
и не уходит в фон сам, поэтому в автозапуске нужен `&`.

### Эндпоинты (порт 8080)

| Путь | Что отдаёт |
|---|---|
| `/api/v1/clock` | Все данные для часов (баланс, погода, курсы, рынки, сводка) |
| `/api/v1/status` | Диагностика источников: возраст данных и ошибки |
| `/api/balance` | Старый формат для прежней прошивки |
| `/api/v1/quote` | Одна цитата: `?i=N` по номеру или `?random=1` |
| `POST /api/v1/sensors` | Показания часов раз в 30 минут |
| `/api/v1/history` | История для графиков: `?hours=24&points=144&fields=t,p`; `hours` до 720 (неделя 168/84, месяц 720/120) |
| `/api/v1/net` | Internet checker: контрольные точки, аптайм и нагрузка роутера; `?force=1` — проверить сейчас |
| `POST /api/v1/reboot` | Перезагрузить роутер (заголовок `X-Token` = `REBOOT_TOKEN`) |
| `POST /api/v1/speed` | Запустить тест скорости; `GET` — текущая и средняя скорость, Мбит/с |
| `POST /api/v1/ookla` | Запустить Speedtest by Ookla; `GET` — фаза, пинг, джиттер, загрузка, отдача, потери, сервер |
| `/api/v1/forecast` | Погода целиком: сейчас, за сегодня, по часам на сутки, восход и закат |
| `/api/v1/day` | Факты о дне из Википедии: `?m=10&d=13`, `&fmt=txt` — простым текстом для часов |

Опциональные параметры в `server.conf`: `LAT`, `LON`, `LOW_BALANCE`, `HOST`, `PORT`, `NET_CHECKS`, `NET_INTERVAL`, `REBOOT_TOKEN`, `SPEED_URL`, `SPEED_MAX_SEC`, `OOKLA_SERVER`, `OOKLA_BIN`.
