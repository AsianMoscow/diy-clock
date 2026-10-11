#!/bin/sh
# Обновление сервера часов на роутере:
#   git pull -> зависимости (если менялся requirements.txt) -> перезапуск.
# Запуск: /root/diy-clock/server/update.sh      (или просто clock-update)
#         update.sh -f   — перезапустить, даже если обновлений нет
set -e

# readlink -f: через ссылку /usr/bin/clock-update тоже находим настоящую папку
DIR="$(dirname "$(readlink -f "$0")")"
REPO="$(cd "$DIR/.." && pwd)"
LOG=/tmp/clock-server.log

server_pids() {
    ps | grep -F "$DIR/server.py" | grep -v grep | awk '{print $1}'
}

cd "$REPO"
echo ">> Ветка: $(git rev-parse --abbrev-ref HEAD)"
OLD=$(git rev-parse HEAD)
git pull --ff-only
NEW=$(git rev-parse HEAD)

if [ "$OLD" = "$NEW" ] && [ "$1" != "-f" ]; then
    echo ">> Обновлений нет: $(git log --oneline -1)"
    exit 0
fi

if [ "$OLD" != "$NEW" ]; then
    echo ">> Изменения:"
    git log --oneline "$OLD..$NEW"
    if ! git diff --quiet "$OLD" "$NEW" -- server/requirements.txt; then
        echo ">> Изменились зависимости, обновляю venv"
        "$DIR/install.sh"
    fi
fi

# Остановка: SIGTERM, сервер при этом сохраняет историю графиков
PIDS=$(server_pids)
if [ -n "$PIDS" ]; then
    echo ">> Останавливаю сервер ($PIDS)"
    kill $PIDS
    for i in 1 2 3 4 5 6 7 8 9 10; do
        [ -z "$(server_pids)" ] && break
        sleep 1
    done
    PIDS=$(server_pids)
    [ -n "$PIDS" ] && kill -9 $PIDS
fi

echo ">> Запускаю"
# trap '' HUP: сервер не завершится, когда закроется SSH-сессия, из которой его перезапустили
( trap '' HUP; exec "$DIR/run.sh" ) >"$LOG" 2>&1 &
sleep 4

if [ -n "$(server_pids)" ]; then
    echo ">> Работает: $(git log --oneline -1)"
    tail -n 3 "$LOG"
else
    echo "!! Сервер не запустился, лог:" >&2
    tail -n 20 "$LOG" >&2
    exit 1
fi
