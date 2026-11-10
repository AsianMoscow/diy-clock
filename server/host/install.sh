#!/bin/bash
# =====================================================================
#  Сервер часов на хостинге — установка одной командой
# =====================================================================
# С GitHub (репозиторий приватный — нужен fine-grained токен, Contents: Read-only):
#
#   T=github_pat_ВАШ_ТОКЕН; curl -fsSL -H "Authorization: Bearer $T" -H "Accept: application/vnd.github.raw" "https://api.github.com/repos/AsianMoscow/diy-clock/contents/server/host/install.sh?ref=dev" | GH_TOKEN=$T bash
#
# Из архива (diy-clock.zip загружен на хостинг):
#
#   unzip -o diy-clock.zip && bash diy-clock/server/host/install.sh
#
# Не от root — то же через sudo (sudo -E bash …). Повторный запуск безопасен: обновляет код,
# настройки и токен не трогает.
#
# Что делает:
#   1. пакеты: python3, venv, git, curl, ping
#   2. код в /opt/diy-clock (git, только папка server; без токена — копия из архива)
#   3. настройки /etc/diy-clock/server.conf: порт 777, токен для часов, логин кабинета;
#      старый server.conf с роутера подхватывается (логин, пароль, координаты, токен)
#   4. данные в /var/lib/diy-clock; history.json с роутера — тоже подхватывается
#   5. служба systemd diy-clock (своя учётка diyclock, порт 777 без root)
#   6. автообновление с GitHub раз в 5 минут (таймер diy-clock-update)
#   7. порт 777 в ufw / firewalld, проверка DNS домена, проверка ответа
#
# Переменные (необязательно): DOMAIN, PORT, BRANCH, GH_TOKEN, BILL_LOGIN, BILL_PASSWORD,
#   OLD_CONF_PATH, OLD_HISTORY_PATH (старые server.conf и history.json с роутера)

set -euo pipefail

DOMAIN="${DOMAIN:-clock.blackcamel.ru}"
PORT="${PORT:-777}"
BRANCH="${BRANCH:-dev}"
REPO="AsianMoscow/diy-clock"
REPO_URL="${REPO_URL:-https://github.com/$REPO.git}"
APP=/opt/diy-clock
DATA=/var/lib/diy-clock
CONF_DIR=/etc/diy-clock
CONF=$CONF_DIR/server.conf
CRED=$CONF_DIR/git-credentials
SVC=diy-clock
USR=diyclock

step() { printf '\n\033[36m>> %s\033[0m\n' "$*"; }
ok()   { printf '   %s\n' "$*"; }
warn() { printf '\033[33m!! %s\033[0m\n' "$*"; }
die()  { printf '\033[31m!! %s\033[0m\n' "$*" >&2; exit 1; }

# Вопросы — с клавиатуры, даже когда скрипт пришёл через curl | bash
TTY=
if (exec </dev/tty) 2>/dev/null; then exec 3</dev/tty; TTY=1; fi
ask() {        # ask "вопрос" [скрыто] -> REPLY ("" без терминала)
    REPLY=""
    [ -n "$TTY" ] || return 0
    printf '%s' "$1" >/dev/tty
    if [ "${2:-}" = secret ]; then
        stty -echo </dev/tty 2>/dev/null || true
        IFS= read -r REPLY <&3 || true
        stty echo </dev/tty 2>/dev/null || true
        printf '\n' >/dev/tty
    else
        IFS= read -r REPLY <&3 || true
    fi
}

# Всё тело — в функции: при curl | bash скрипт читается целиком до запуска,
# и никакая команда внутри не «съест» его остаток со стандартного ввода
main() {
exec </dev/null
export GIT_TERMINAL_PROMPT=0       # неверный токен — ошибка, а не вопрос «Username:»

[ "$(id -u)" = 0 ] || die "нужен root: sudo -E bash $0"
command -v systemctl >/dev/null && [ -d /run/systemd/system ] || die "нужен Linux с systemd"
echo "$PORT" | grep -Eq '^[0-9]+$' || die "PORT должен быть числом"

# Откуда запущены: из распакованного архива — рядом лежит server.py
SRC=
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
    d="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
    [ -f "$d/server.py" ] && SRC="$d"
fi
ARCHIVE_ROOT=
[ -n "$SRC" ] && ARCHIVE_ROOT="$(cd "$SRC/.." && pwd)"

echo "Сервер часов: http://$DOMAIN:$PORT  (ветка $BRANCH)"

# ---------- 1. Пакеты ----------
step "Пакеты"
if command -v apt-get >/dev/null; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq || warn "apt-get update не удался — ставлю из того, что есть"
    apt-get install -y -qq python3 python3-venv python3-pip git curl ca-certificates iputils-ping >/dev/null
elif command -v dnf >/dev/null; then
    dnf install -y -q python3 python3-pip git curl ca-certificates iputils >/dev/null
elif command -v yum >/dev/null; then
    yum install -y -q python3 python3-pip git curl ca-certificates iputils >/dev/null
else
    warn "не знаю пакетный менеджер — нужны python3 (с venv), git, curl, ping"
fi
command -v python3 >/dev/null || die "python3 не установился"
command -v git >/dev/null || die "git не установился"
python3 -c 'import sys; sys.exit(sys.version_info < (3, 8))' || die "нужен Python 3.8+, а тут $(python3 -V)"
python3 -c 'import venv, ensurepip' 2>/dev/null || die "нет модуля venv: apt-get install python3-venv"
ok "$(python3 -V), $(git --version)"

# ---------- 2. Учётка и папки ----------
step "Учётка $USR и папки"
NOLOGIN="$(command -v nologin || echo /bin/false)"
id -u "$USR" >/dev/null 2>&1 || useradd --system --home-dir "$DATA" --no-create-home --shell "$NOLOGIN" "$USR"
install -d -m 755 "$APP"
install -d -m 750 -o "$USR" -g "$USR" "$DATA"
install -d -m 750 -g "$USR" "$CONF_DIR"
ok "код $APP, данные $DATA, настройки $CONF_DIR"

# ---------- 3. Код ----------
step "Код"
if [ -z "${GH_TOKEN:-}" ] && [ ! -d "$APP/.git" ] && [ ! -s "$CRED" ]; then
    if [ -n "$SRC" ]; then
        echo "   Токен GitHub нужен для автообновления (fine-grained, diy-clock, Contents: Read-only)."
        ask "   Токен (Enter — поставить из архива без автообновления): " secret
        GH_TOKEN="$REPLY"
    else
        die "нет ни токена GitHub (GH_TOKEN=…), ни архива рядом — см. начало этого файла"
    fi
fi
if [ -n "${GH_TOKEN:-}" ]; then
    umask 077
    printf 'https://AsianMoscow:%s@github.com\n' "$GH_TOKEN" >"$CRED"
    umask 022
    chmod 600 "$CRED"
fi

git_app() { git -C "$APP" -c safe.directory="$APP" "$@"; }

from_archive() {
    [ -n "$SRC" ] || die "клонировать не удалось, а архива рядом нет"
    if [ -d "$APP/.git" ]; then
        mv "$APP" "$APP.old.$(date +%Y%m%d%H%M%S)"
        install -d -m 755 "$APP"
    fi
    install -d -m 755 "$APP/server"
    # venv и личные файлы из архива не берём
    (cd "$SRC" && tar --exclude=./venv --exclude=./server.conf --exclude='./history.json*' \
        --exclude=./sources_cache.json --exclude=./facts --exclude=__pycache__ -cf - .) |
        tar -C "$APP/server" -xf -
    chown -R root:root "$APP/server"
    ok "скопирован из архива $SRC (автообновления с GitHub нет; потом — запустить установку с токеном)"
}

if [ -d "$APP/.git" ]; then
    ok "уже есть git-копия, обновляю"
    git_app pull --ff-only -q || warn "git pull не удался — оставляю как есть"
    git_app fetch --tags -q 2>/dev/null || true
elif [ -s "$CRED" ]; then
    if [ -e "$APP/server" ]; then
        old="$APP.old.$(date +%Y%m%d%H%M%S)"
        warn "$APP без git — переношу в $old"
        mv "$APP" "$old"
        install -d -m 755 "$APP"
    fi
    rm -rf "$APP.tmp"
    if git -c credential.helper="store --file=$CRED" clone -q --filter=blob:none --sparse \
           -b "$BRANCH" "$REPO_URL" "$APP.tmp" 2>&1 | sed 's/^/   /' &&
       git -C "$APP.tmp" config credential.helper "store --file=$CRED" &&
       git -C "$APP.tmp" sparse-checkout set server &&
       [ -f "$APP.tmp/server/host/update.sh" ]; then
        rm -rf "$APP" && mv "$APP.tmp" "$APP"
        ok "склонирован $REPO ($BRANCH) — будет обновляться с GitHub сам"
    else
        rm -rf "$APP.tmp"
        if [ -n "$SRC" ]; then
            warn "с GitHub не вышло (неверный токен или в ветке $BRANCH ещё нет server/host) — ставлю из архива"
            from_archive
        else
            die "не удалось склонировать $REPO ветку $BRANCH: проверьте токен и что в ветке есть server/host"
        fi
    fi
else
    from_archive
fi

S="$APP/server"
[ -f "$S/server.py" ] || die "нет $S/server.py"
chmod 755 "$S"/*.sh "$S"/host/*.sh

# ---------- 4. Настройки ----------
step "Настройки $CONF"
touch "$CONF"
chown root:"$USR" "$CONF"
chmod 640 "$CONF"

# setconf KEY VALUE — заменить или добавить KEY='VALUE' (кавычки внутри экранируются)
setconf() {
    local v
    v=$(printf '%s' "$2" | sed "s/'/'\\\\''/g")
    K="$1" L="$1='$v'" awk '
        BEGIN { k = ENVIRON["K"]; l = ENVIRON["L"] }
        index($0, k "=") == 1 && !done { print l; done = 1; next }
        { print }
        END { if (!done) print l }' "$CONF" >"$CONF.tmp"
    cat "$CONF.tmp" >"$CONF" && rm -f "$CONF.tmp"
}
getconf() { ( set -a; . "$CONF" >/dev/null 2>&1; set +a; eval "printf '%s' \"\${$1:-}\"" ) 2>/dev/null || true; }

if [ ! -s "$CONF" ]; then
    tr -d '\r' <"$S/server.conf.example" >"$CONF"
    ok "создан из server.conf.example"
fi

# Старый server.conf с роутера: рядом с архивом, в текущей папке или в /tmp/tov
OLD_CONF=
for f in "${OLD_CONF_PATH:-}" ${ARCHIVE_ROOT:+"$ARCHIVE_ROOT/server.conf"} "$PWD/server.conf" /tmp/tov/server.conf; do
    [ -n "$f" ] && [ -f "$f" ] && [ "$(readlink -f "$f")" != "$(readlink -f "$CONF")" ] && { OLD_CONF="$f"; break; }
done
if [ -n "$OLD_CONF" ] && [ "$(getconf BILL_LOGIN)" = "ваш_логин" ]; then
    ok "беру настройки из $OLD_CONF"
    tr -d '\r' <"$OLD_CONF" >"$CONF_DIR/old.conf"
    for k in BILL_URL BILL_LOGIN BILL_PASSWORD LAT LON LOW_BALANCE API_TOKEN REBOOT_TOKEN SPEED_URL OOKLA_SERVER; do
        v=$( ( set -a; . "$CONF_DIR/old.conf" >/dev/null 2>&1; set +a; eval "printf '%s' \"\${$k:-}\"" ) 2>/dev/null || true)
        [ -z "$v" ] && continue
        [ "$k" = REBOOT_TOKEN ] && k=API_TOKEN       # тот же токен — secrets.h на часах менять не надо
        setconf "$k" "$v"
    done
    rm -f "$CONF_DIR/old.conf"
fi

setconf HOST 0.0.0.0
setconf PORT "$PORT"
[ -n "$(getconf REBOOT_CMD)" ] || setconf REBOOT_CMD self

if [ -n "${BILL_LOGIN:-}" ]; then
    setconf BILL_LOGIN "$BILL_LOGIN"
    setconf BILL_PASSWORD "${BILL_PASSWORD:-}"
fi
if [ "$(getconf BILL_LOGIN)" = "ваш_логин" ] || [ -z "$(getconf BILL_LOGIN)" ]; then
    ask "   Логин личного кабинета провайдера (Enter — пропустить): "
    if [ -n "$REPLY" ]; then
        login="$REPLY"
        ask "   Пароль (не виден при вводе): " secret
        setconf BILL_LOGIN "$login"
        setconf BILL_PASSWORD "$REPLY"
    else
        warn "логин не задан — баланса на часах не будет; потом: nano $CONF и diy-clock-update -f"
    fi
else
    ok "логин кабинета: $(getconf BILL_LOGIN)"
fi

TOKEN="$(getconf API_TOKEN)"
if [ -z "$TOKEN" ]; then
    TOKEN="$(python3 -c 'import secrets; print(secrets.token_hex(12))')"
    setconf API_TOKEN "$TOKEN"
    ok "придуман токен для часов: $TOKEN"
else
    ok "токен для часов уже есть"
fi
chown root:"$USR" "$CONF"
chmod 640 "$CONF"

# История графиков с роутера
if [ ! -f "$DATA/history.json" ]; then
    for f in "${OLD_HISTORY_PATH:-}" ${ARCHIVE_ROOT:+"$ARCHIVE_ROOT/history.json"} "$PWD/history.json" /tmp/tov/history.json; do
        if [ -n "$f" ] && [ -f "$f" ]; then
            install -m 640 -o "$USR" -g "$USR" "$f" "$DATA/history.json"
            ok "история графиков взята из $f"
            break
        fi
    done
fi

# ---------- 5. venv ----------
step "Python-окружение (первый раз — минута-две)"
if [ ! -x "$S/venv/bin/python" ]; then
    python3 -m venv "$S/venv"
fi
"$S/venv/bin/pip" install -q --upgrade pip >/dev/null 2>&1 || true
"$S/venv/bin/pip" install -q -r "$S/requirements.txt"
sha256sum "$S/requirements.txt" | cut -d' ' -f1 >"$S/venv/.requirements.sha"
ok "$("$S/venv/bin/python" -c 'import aiohttp; print("aiohttp", aiohttp.__version__)')"

# ---------- 6. systemd ----------
step "Служба $SVC и автообновление"
cat >/etc/systemd/system/$SVC.service <<EOF
[Unit]
Description=DIY Clock server (http://$DOMAIN:$PORT)
After=network-online.target
Wants=network-online.target

[Service]
User=$USR
Group=$USR
Environment=CLOCK_SERVER_CONF=$CONF
Environment=DATA_DIR=$DATA
WorkingDirectory=$DATA
ExecStart=$S/run.sh
Restart=always
RestartSec=3
# порт ниже 1024 без root; ping без root
AmbientCapabilities=CAP_NET_BIND_SERVICE CAP_NET_RAW
CapabilityBoundingSet=CAP_NET_BIND_SERVICE CAP_NET_RAW
NoNewPrivileges=yes
ProtectSystem=full
ProtectHome=yes
PrivateTmp=yes
ReadWritePaths=$DATA

[Install]
WantedBy=multi-user.target
EOF

cat >/etc/systemd/system/$SVC-update.service <<EOF
[Unit]
Description=DIY Clock server: обновление с GitHub
After=network-online.target
Wants=network-online.target

[Service]
Type=oneshot
ExecStart=$S/host/update.sh -q
EOF

cat >/etc/systemd/system/$SVC-update.timer <<EOF
[Unit]
Description=DIY Clock server: проверять обновления раз в 5 минут

[Timer]
OnBootSec=2min
OnUnitActiveSec=5min
RandomizedDelaySec=30

[Install]
WantedBy=timers.target
EOF

ln -sf "$S/host/update.sh" /usr/local/bin/diy-clock-update
systemctl daemon-reload

# Порт занят чем-то чужим?
if command -v ss >/dev/null; then
    busy=$(ss -Hltnp "sport = :$PORT" 2>/dev/null || true)
    if [ -n "$busy" ] && ! systemctl is-active -q "$SVC"; then
        die "порт $PORT уже занят: $busy"
    fi
fi

systemctl enable -q "$SVC.service" "$SVC-update.timer"
systemctl restart "$SVC.service"
systemctl start "$SVC-update.timer"
ok "служба включена, обновление: diy-clock-update (сам — раз в 5 минут)"

# ---------- 7. Сеть ----------
step "Порт $PORT и домен $DOMAIN"
if command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q "Status: active"; then
    ufw allow "$PORT/tcp" >/dev/null && ok "ufw: порт $PORT/tcp открыт"
elif command -v firewall-cmd >/dev/null && firewall-cmd --state >/dev/null 2>&1; then
    firewall-cmd -q --permanent --add-port="$PORT/tcp" && firewall-cmd -q --reload && ok "firewalld: порт $PORT/tcp открыт"
else
    ok "ufw/firewalld не включены — если у хостера фаервол в панели, откройте там $PORT/tcp"
fi

MYIP=$(curl -4 -fsS -m 5 https://api.ipify.org 2>/dev/null || curl -4 -fsS -m 5 https://ifconfig.me 2>/dev/null || true)
DNSIP=$(getent ahostsv4 "$DOMAIN" 2>/dev/null | awk '{print $1; exit}' || true)
if [ -z "$DNSIP" ]; then
    warn "у $DOMAIN нет A-записи — добавьте в DNS: $DOMAIN  A  ${MYIP:-<IP хостинга>}"
elif [ -n "$MYIP" ] && [ "$DNSIP" != "$MYIP" ]; then
    warn "$DOMAIN указывает на $DNSIP, а у этого хостинга IP $MYIP — поправьте A-запись"
else
    ok "$DOMAIN -> $DNSIP"
fi

# ---------- 8. Проверка ----------
step "Проверка"
up=
for _ in $(seq 1 20); do
    if curl -fsS -m 3 -H "X-Token: $TOKEN" "http://127.0.0.1:$PORT/api/v1/status" >/dev/null 2>&1; then up=1; break; fi
    sleep 1
done
if [ -z "$up" ]; then
    journalctl -u "$SVC" -n 25 --no-pager || true
    die "сервер не отвечает на порту $PORT — журнал выше"
fi
ok "$(curl -fsS -m 3 "http://127.0.0.1:$PORT/")"

cat <<EOF

$(printf '\033[32m')Готово: http://$DOMAIN:$PORT$(printf '\033[0m')

В прошивку часов — firmware/include/secrets.h:
    #define SERVER_HOST "$DOMAIN"
    #define API_TOKEN   "$TOKEN"
и перешить. Порт $PORT уже в config.h. Часы с SOS можно перенастроить и без
перешивки: «Настройки» → «Режим SOS» → страница 192.168.4.1 → «Сервер» = $DOMAIN
(токен всё равно нужен в прошивке).

Полезное:
    journalctl -u $SVC -f         журнал сервера
    diy-clock-update -f           обновить с GitHub и перезапустить
    nano $CONF   потом   systemctl restart $SVC
    curl -H "X-Token: $TOKEN" http://$DOMAIN:$PORT/api/v1/status
EOF
}

main "$@"
