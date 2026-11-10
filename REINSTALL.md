# Переустановка сервера часов

Сервер часов живёт на хостинге: `http://clock.blackcamel.ru:777`. Шпаргалка на случай, когда
хостинг новый или переустановлен начисто. Время — 5 минут. Подробности — README, раздел
«Сервер на хостинге с нуля».

## 0. Что нужно под рукой

- VPS на Debian 11+ / Ubuntu 20.04+ с root по SSH.
- A-запись в DNS: `clock.blackcamel.ru` → IP хостинга (проверка: `nslookup clock.blackcamel.ru`).
- Токен GitHub (Settings → Developer settings → Fine-grained tokens): репозиторий **только
  `diy-clock`**, Permissions → **Contents: Read-only**. Без токена — ставится из архива,
  но без автообновления.
- Логин и пароль личного кабинета провайдера (для баланса на часах).
- Если есть — старые `server.conf` и `history.json` (с роутера или прошлого хостинга):
  положить на хостинг в `/tmp/tov/`, установщик их подхватит.

## 1. Одна команда на хостинге

С GitHub:

```sh
T=github_pat_ВАШ_ТОКЕН; curl -fsSL -H "Authorization: Bearer $T" -H "Accept: application/vnd.github.raw" "https://api.github.com/repos/AsianMoscow/diy-clock/contents/server/host/install.sh?ref=dev" | GH_TOKEN=$T bash
```

Или из архива (`diy-clock.zip` в текущей папке):

```sh
apt-get install -y unzip; unzip -o diy-clock.zip && bash diy-clock/server/host/install.sh
```

Архив распаковывать на хостинге, а не на Windows: иначе у `.sh` испортятся концы строк.

## 2. Часы

Установщик в конце покажет:

```cpp
#define SERVER_HOST "clock.blackcamel.ru"
#define API_TOKEN   "…"
```

Вписать в `firmware/include/secrets.h` и перешить (`pio run -e ota -t upload` или `-e usb`).
Если токен остался прежним (взят из старого `server.conf`) — перешивать не нужно.

## 3. Проверка

| Что | Команда на хостинге | Ожидаемо |
|---|---|---|
| Служба | `systemctl status diy-clock` | `active (running)` |
| Ответ | `curl -s http://127.0.0.1:777/` | `DIY Clock server X.Y.Z: работает` |
| Снаружи | с ПК: `http://clock.blackcamel.ru:777/` в браузере | то же |
| Часы | `journalctl -u diy-clock -n 20` | запросы `GET /api/v1/clock` от домашнего IP |
| Автообновление | `systemctl list-timers diy-clock-update` | следующий запуск через ≤ 5 мин |

Снаружи не открывается, а на хостинге отвечает — фаервол в панели хостера: открыть 777/tcp.
Внизу часов «неверный API_TOKEN» — токены в `secrets.h` и `/etc/diy-clock/server.conf` разные.

## 4. Перенос данных на другой хостинг

```sh
# на старом хостинге
cat /etc/diy-clock/server.conf | ssh root@НОВЫЙ "mkdir -p /tmp/tov && cat > /tmp/tov/server.conf"
cat /var/lib/diy-clock/history.json | ssh root@НОВЫЙ "cat > /tmp/tov/history.json"
```

Затем шаг 1 на новом хостинге и A-запись `clock.blackcamel.ru` → новый IP. Токен переедет вместе
с `server.conf`, часы перешивать не нужно.
