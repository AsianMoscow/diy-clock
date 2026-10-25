#!/bin/sh
# Установка сервера часов на чистый роутер OpenWrt — всё за один запуск.
#
#   sh setup.sh              — IP роутера определится сам (LAN-интерфейс)
#   sh setup.sh 192.168.1.10 — указать IP вручную
#
# Что делает (повторный запуск безопасен — уже сделанное пропускает):
#   1. пакеты (python3, venv, pip, git, curl)
#   2. код в /root/diy-clock: git-клон только папки server (нужен токен GitHub),
#      а если клон не удался — копия из этого архива (без автообновления с GitHub)
#   3. server.conf: HOST = IP роутера, логин/пароль кабинета, шлюз для Internet checker
#   4. venv и зависимости (install.sh)
#   5. автозапуск, clock-update, cron каждые 5 минут, NTP-сервер для часов
#   6. постоянный IP часов в DHCP (x.x.x.64, OTA шьёт туда)
#   7. Speedtest by Ookla (по желанию), папка в бэкап sysupgrade
#   8. запуск и проверка
#
# Сохранённые файлы подхватываются, если положить их рядом с архивом в /tmp/tov/:
#   server.conf, history.json

set -e

TARGET=/root/diy-clock
REPO_URL=https://AsianMoscow@github.com/AsianMoscow/diy-clock.git
BRANCH=dev
CLOCK_MAC='50:02:91:CA:08:BC'
CLOCK_NAME='ESP8266-Clock-Display'
STASH=/tmp/tov

SRC="$(dirname "$(readlink -f "$0")")"       # папка server из архива

step() { printf '\n\033[36m>> %s\033[0m\n' "$*"; }
warn() { printf '\033[33m!! %s\033[0m\n' "$*"; }
die()  { printf '\033[31m!! %s\033[0m\n' "$*" >&2; exit 1; }

[ "$(id -u)" = 0 ] || die "запускать от root"
command -v opkg >/dev/null || die "это не OpenWrt (нет opkg)"

# ---------- IP роутера ----------
IP="$1"
if [ -z "$IP" ]; then
    IP=$(uci -q get network.lan.ipaddr | cut -d/ -f1 | awk '{print $1}')
fi
if [ -z "$IP" ]; then
    IP=$(ip -4 -o addr show br-lan 2>/dev/null | awk '{print $4; exit}' | cut -d/ -f1)
fi
echo "$IP" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$' \
    || die "не удалось определить IP роутера — запустите: sh setup.sh <IP>"
NET="${IP%.*}"
CLOCK_IP="$NET.64"
GW=$(ip -4 route show default 2>/dev/null | awk '{print $3; exit}')

echo "IP роутера:  $IP"
echo "Шлюз:        ${GW:-не найден}"
echo "IP часов:    $CLOCK_IP"
printf 'Всё верно? [Y/n] '
read -r ans
case "$ans" in n|N) die "отменено. Укажите IP вручную: sh setup.sh <IP>" ;; esac

# ---------- 1. Пакеты ----------
step "Пакеты"
opkg update >/dev/null || warn "opkg update не удался — пробую ставить из кэша"
for p in python3-light python3-venv python3-pip git git-http ca-bundle curl; do
    if opkg list-installed | grep -q "^$p "; then
        echo "   $p — уже есть"
    else
        opkg install "$p" >/dev/null 2>&1 && echo "   $p — установлен" || warn "$p не установился"
    fi
done
command -v python3 >/dev/null || die "python3 не установился"
command -v git >/dev/null || die "git не установился"
git config --global core.pager cat
git config --global credential.helper store

# ---------- 2. Код ----------
step "Код в $TARGET"
if [ -d "$TARGET/.git" ]; then
    echo "   уже есть git-копия, обновляю"
    (cd "$TARGET" && git pull --ff-only -q) || warn "git pull не удался — оставляю как есть"
else
    if [ -d "$TARGET" ]; then
        OLD="$TARGET.old.$(date +%Y%m%d%H%M%S)"
        warn "$TARGET есть, но без git — переношу в $OLD"
        mv "$TARGET" "$OLD"
        [ -f "$OLD/server/server.conf" ] && cp "$OLD/server/server.conf" "$STASH/server.conf.prev" 2>/dev/null || true
        [ -f "$OLD/server/history.json" ] && cp "$OLD/server/history.json" "$STASH/history.json.prev" 2>/dev/null || true
    fi
    echo "   Клонирую с GitHub (ветка $BRANCH)."
    echo "   Пароль = fine-grained токен (только diy-clock, Contents: Read-only)."
    echo "   Вставка в PuTTY — правой кнопкой, символы не видны. Enter без токена — поставить из архива."
    cd /root
    if git clone --filter=blob:none --sparse -b "$BRANCH" "$REPO_URL" "$TARGET" \
       && (cd "$TARGET" && git sparse-checkout set server); then
        echo "   клон готов — сервер будет обновляться с GitHub сам"
    else
        rm -rf "$TARGET"
        warn "клон не удался — ставлю из архива (автообновления с GitHub не будет, сторож работает)"
        mkdir -p "$TARGET/server"
        cp -a "$SRC/." "$TARGET/server/"
        rm -rf "$TARGET/server/venv" "$TARGET/server/server.conf" "$TARGET/server/history.json"
        cd "$TARGET"
        git init -q -b "$BRANCH" 2>/dev/null || { git init -q; git checkout -q -b "$BRANCH"; }
        git config user.name router && git config user.email router@localhost
        git add server && git commit -q -m "установка из архива"
        git remote add origin "$REPO_URL"
        echo "   Подключить GitHub позже:  cd $TARGET && git fetch origin $BRANCH && git reset --hard origin/$BRANCH"
    fi
fi

S="$TARGET/server"
chmod +x "$S"/*.sh

# ---------- 3. server.conf ----------
step "Настройки server.conf"
if [ ! -f "$S/server.conf" ]; then
    for f in "$STASH/server.conf" "$STASH/server.conf.prev"; do
        if [ -f "$f" ]; then cp "$f" "$S/server.conf"; echo "   взят сохранённый $f"; break; fi
    done
fi
[ -f "$S/server.conf" ] || cp "$S/server.conf.example" "$S/server.conf"
tr -d '\r' <"$S/server.conf" >"$S/server.conf.tmp" && mv "$S/server.conf.tmp" "$S/server.conf"
chmod 600 "$S/server.conf"

# setconf KEY VALUE — заменить/добавить строку KEY='VALUE' (спецсимволы безопасны)
setconf() {
    v=$(printf '%s' "$2" | sed "s/'/'\\\\''/g")
    K="$1" L="$1='$v'" awk '
        BEGIN { k = ENVIRON["K"]; l = ENVIRON["L"] }
        index($0, k "=") == 1 && !done { print l; done = 1; next }
        { print }
        END { if (!done) print l }' "$S/server.conf" >"$S/server.conf.tmp"
    mv "$S/server.conf.tmp" "$S/server.conf"
    chmod 600 "$S/server.conf"
}

setconf HOST "$IP"
echo "   HOST=$IP"

if grep -q "^BILL_LOGIN='ваш_логин'" "$S/server.conf" || ! grep -q '^BILL_LOGIN=' "$S/server.conf"; then
    printf '   Логин личного кабинета (Enter — пропустить): '
    read -r login
    if [ -n "$login" ]; then
        printf '   Пароль (не виден при вводе): '
        stty -echo 2>/dev/null; read -r pass; stty echo 2>/dev/null; echo
        setconf BILL_LOGIN "$login"
        setconf BILL_PASSWORD "$pass"
    else
        warn "логин не задан — баланс на часах не появится; потом: vi $S/server.conf"
    fi
else
    echo "   логин кабинета уже вписан"
fi

# Internet checker: шлюз в стандартном списке — старый Keenetic 192.168.10.1
if [ -n "$GW" ] && [ "$GW" != "192.168.10.1" ] && ! grep -q '^NET_CHECKS=' "$S/server.conf"; then
    cat >>"$S/server.conf" <<EOF

# Добавлено setup.sh: шлюз нового роутера вместо 192.168.10.1
NET_CHECKS='
Шлюз|ping|$GW
Интернет (Яндекс DNS)|ping|77.88.8.8
DNS|dns|ya.ru
Яндекс|http|https://ya.ru
Google|http|https://www.google.com/generate_204
Туннель AWG|ping|1.1.1.1@awg3pl
YouTube через туннель|http|https://www.youtube.com@awg3pl
Instagram через туннель|http|https://www.instagram.com@awg3pl
'
EOF
    echo "   шлюз для Internet checker: $GW"
fi

# История графиков
if [ ! -f "$S/history.json" ]; then
    for f in "$STASH/history.json" "$STASH/history.json.prev"; do
        if [ -f "$f" ]; then cp "$f" "$S/history.json"; echo "   история графиков взята из $f"; break; fi
    done
fi

# ---------- 4. venv ----------
step "venv и зависимости (может занять несколько минут)"
"$S/install.sh"

# ---------- 5. Автозапуск, cron, NTP ----------
step "Автозапуск, автообновление, NTP"
RUNLINE="$S/run.sh >/tmp/clock-server.log 2>&1 &"
if grep -qF "$S/run.sh" /etc/rc.local 2>/dev/null; then
    echo "   автозапуск уже есть"
elif grep -q '^exit 0' /etc/rc.local 2>/dev/null; then
    awk -v l="$RUNLINE" '/^exit 0/ && !d { print l; d = 1 } { print }' /etc/rc.local >/tmp/rc.local.new
    cat /tmp/rc.local.new >/etc/rc.local && rm -f /tmp/rc.local.new
    echo "   добавлен в /etc/rc.local"
else
    echo "$RUNLINE" >>/etc/rc.local
    echo "   добавлен в /etc/rc.local"
fi

ln -sf "$S/update.sh" /usr/bin/clock-update
touch /etc/crontabs/root
grep -qF "$S/update.sh" /etc/crontabs/root \
    || echo "*/5 * * * * $S/update.sh -q" >>/etc/crontabs/root
/etc/init.d/cron enable
/etc/init.d/cron restart
echo "   cron: каждые 5 минут clock-update -q"

uci set system.ntp.enable_server='1'
uci commit system
/etc/init.d/sysntpd restart >/dev/null 2>&1 || true
echo "   NTP-сервер включён"

# ---------- 6. IP часов ----------
step "Постоянный IP часов: $CLOCK_IP"
if uci show dhcp 2>/dev/null | grep -qi "mac='$CLOCK_MAC'"; then
    sec=$(uci show dhcp | grep -i "mac='$CLOCK_MAC'" | head -n1 | cut -d. -f2)
    uci set "dhcp.$sec.ip=$CLOCK_IP"
    echo "   запись была — IP обновлён"
else
    uci add dhcp host >/dev/null
    uci set dhcp.@host[-1].name="$CLOCK_NAME"
    uci set dhcp.@host[-1].mac="$CLOCK_MAC"
    uci set dhcp.@host[-1].ip="$CLOCK_IP"
fi
uci commit dhcp
/etc/init.d/dnsmasq restart >/dev/null 2>&1 || true

# ---------- 7. Speedtest и бэкап ----------
if command -v speedtest >/dev/null; then
    step "Speedtest by Ookla уже установлен"
else
    printf '\nПоставить Speedtest by Ookla (вкладка «Speedtest» на часах)? [Y/n] '
    read -r ans
    case "$ans" in
        n|N) ;;
        *)
            case "$(uname -m)" in
                aarch64) A=aarch64 ;; armv7*) A=armhf ;; x86_64) A=x86_64 ;; *) A= ;;
            esac
            if [ -n "$A" ]; then
                cd /tmp
                if curl -fsSL -o ookla.tgz "https://install.speedtest.net/app/cli/ookla-speedtest-1.2.0-linux-$A.tgz" \
                   && tar xzf ookla.tgz speedtest; then
                    mv speedtest /usr/bin/ && chmod +x /usr/bin/speedtest
                    HOME=/root speedtest --accept-license --accept-gdpr -L >/dev/null 2>&1 || true
                    echo "   установлен"
                else
                    warn "не скачался — вкладка Speedtest не будет работать"
                fi
                rm -f /tmp/ookla.tgz
            else
                warn "нет сборки Speedtest под $(uname -m)"
            fi
            ;;
    esac
fi

grep -qxF "$TARGET/" /etc/sysupgrade.conf 2>/dev/null || echo "$TARGET/" >>/etc/sysupgrade.conf
echo "   $TARGET/ добавлена в бэкап (переживёт sysupgrade)"

# ---------- 8. Запуск ----------
step "Запуск сервера"
clock-update -f || die "сервер не запустился — смотрите /tmp/clock-server.log"
sleep 2
if curl -fsS -m 10 "http://$IP:8080/api/v1/status" | head -c 160; then
    echo
    printf '\n\033[32mГотово. Сервер часов: http://%s:8080\033[0m\n' "$IP"
else
    warn "сервер запущен, но не отвечает на http://$IP:8080 — смотрите /tmp/clock-server.log"
fi

cat <<EOF

Осталось на ПК (если IP роутера поменялся):
  .\\set-ip.ps1 -RouterIp $IP
  затем перешить часы: по воздуху  cd firmware; pio run -e ota -t upload
                       или по USB  cd firmware; pio run -e usb -t upload
  Сменилась сеть Wi-Fi — поправьте WIFI_SSID / WIFI_PASS в firmware\\include\\secrets.h и шейте по USB.
EOF
