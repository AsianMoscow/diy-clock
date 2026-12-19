# Переустановка сервера часов на роутере

> **Сейчас production — VPS:** сервер часов работает на `195.181.210.161`
> (`https://clock.195-181-210-161.sslip.io`, часы — `http://clock.195-181-210-161.sslip.io:8080`).
> Установка и эксплуатация на VPS — в [VPS.md](VPS.md). Эта шпаргалка нужна только для возврата
> на роутер или если роутер снова понадобится как запасной сервер.

Шпаргалка на случай, когда роутер перепрошит начисто (OpenWrt 24.x, Pi = `192.168.10.10`).
Время — 10 минут. Подробности — в README, раздел «Сервер на роутере с нуля».

## 0. Что нужно под рукой

- SSH на роутер: `ssh root@192.168.10.10`
- Токен GitHub (Settings → Developer settings → Fine-grained tokens):
  репозиторий **только `diy-clock`**, Permissions → **Contents: Read-only**.
  Ошибка `Write access to repository not granted` = в токене не выбран репозиторий или нет Contents.
- Логин и пароль от личного кабинета (для `server.conf`).

## 1. Пакеты и git

```sh
opkg update
opkg install python3-light python3-venv python3-pip git git-http ca-bundle curl
git config --global core.pager cat
git config --global credential.helper store
```

## 2. Только папка `server`

```sh
cd /root
git clone --filter=blob:none --sparse -b dev https://AsianMoscow@github.com/AsianMoscow/diy-clock.git
cd diy-clock && git sparse-checkout set server
```

Пароль = токен (вставка в PuTTY — правой кнопкой, символы не видны). Запомнится сам.

## 3. Настройки и venv

```sh
cd /root/diy-clock/server
cp server.conf.example server.conf && chmod 600 server.conf
vi server.conf      # BILL_LOGIN, BILL_PASSWORD, HOST=192.168.10.10, PORT=8080
./install.sh
```

vi: `i` — правка, `Esc` — выход из правки, `:wq` — сохранить, `:q!` — выйти без сохранения.

## 4. Автозапуск, автообновление, NTP

```sh
sed -i 's|^exit 0|/root/diy-clock/server/run.sh >/tmp/clock-server.log 2>\&1 \&\nexit 0|' /etc/rc.local
ln -sf /root/diy-clock/server/update.sh /usr/bin/clock-update
echo '*/5 * * * * /root/diy-clock/server/update.sh -q' >> /etc/crontabs/root
/etc/init.d/cron enable && /etc/init.d/cron restart
uci set system.ntp.enable_server='1' && uci commit system && /etc/init.d/sysntpd restart
clock-update -f
```

## 5. IP часов закрепить (OTA шьёт на `.64`)

```sh
uci add dhcp host
uci set dhcp.@host[-1].name='ESP8266-Clock-Display'
uci set dhcp.@host[-1].mac='50:02:91:CA:08:BC'
uci set dhcp.@host[-1].ip='192.168.10.64'
uci commit dhcp && /etc/init.d/dnsmasq restart
```

## 6. Speedtest by Ookla (вкладка «Speedtest» на часах)

```sh
cd /tmp
wget https://install.speedtest.net/app/cli/ookla-speedtest-1.2.0-linux-aarch64.tgz
tar xzf ookla-speedtest-1.2.0-linux-aarch64.tgz speedtest
mv speedtest /usr/bin/ && chmod +x /usr/bin/speedtest
speedtest --accept-license --accept-gdpr
```

## 7. Проверка

```sh
curl -s http://192.168.10.10:8080/api/v1/status
cat /tmp/clock-update.log
```

## Не забыть

- `server.conf` и `history.json` в git не хранятся — история графиков после переустановки начнётся заново.
  Сохранить заранее: `scp -O root@192.168.10.10:/root/diy-clock/server/history.json .`
- Чтобы пережить `sysupgrade`: System → Backup / Flash Firmware → Configuration → добавить `/root/diy-clock/`.
- Если у роутера сменился IP — поправить `SERVER_HOST` в `firmware/include/secrets.h`
  и перешить часы: `cd firmware` → `pio run -e ota -t upload`.
