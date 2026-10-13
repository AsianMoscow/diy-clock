#!/bin/sh
# Обновление сервера часов на роутере:
#   git pull -> зависимости (если менялся requirements.txt) -> перезапуск.
# Заодно сторож: если сервер не работает — запускает его.
#
# Вручную:  clock-update        (ссылка /usr/bin/clock-update на этот файл)
#           clock-update -f     — перезапустить, даже если обновлений нет
# По cron:  */5 * * * * /root/diy-clock/server/update.sh -q
#           -q — тихо, пишет только в журнал /tmp/clock-update.log
set -e

# cron запускает с пустым окружением — git нужен HOME (токен и настройки в /root)
export HOME="${HOME:-/root}"
export PATH="/usr/sbin:/usr/bin:/sbin:/bin:$PATH"

# readlink -f: через ссылку /usr/bin/clock-update тоже находим настоящую папку
DIR="$(dirname "$(readlink -f "$0")")"
REPO="$(cd "$DIR/.." && pwd)"
LOG=/tmp/clock-server.log
JOURNAL=/tmp/clock-update.log
LOCK=/tmp/clock-update.lock

FORCE=0
QUIET=0
for a in "$@"; do
    case "$a" in
        -f) FORCE=1 ;;
        -q) QUIET=1 ;;
    esac
done

say() {
    [ "$QUIET" = 1 ] || echo "$@"
}

journal() {
    echo "$(date '+%F %T') $*" >>"$JOURNAL"
    # журнал в оперативной памяти — держим последние 200 строк
    tail -n 200 "$JOURNAL" >"$JOURNAL.tmp" && mv "$JOURNAL.tmp" "$JOURNAL"
    say ">> $*"
}

# PID процессов сервера — по командной строке из /proc (не зависит от вида ps)
server_pids() {
    for p in /proc/[0-9]*; do
        # процесс мог завершиться, пока мы перебираем список — ошибки чтения прячем
        { tr '\0' ' ' <"$p/cmdline"; } 2>/dev/null | grep -qF "$DIR/server.py" && echo "${p#/proc/}"
    done
    return 0
}

# Не запускаться дважды одновременно (cron + ручной запуск).
# Блокировка старше 10 минут — остаток от прерванного запуска, снимаем.
[ -n "$(find "$LOCK" -maxdepth 0 -mmin +10 2>/dev/null)" ] && rmdir "$LOCK"
if ! mkdir "$LOCK" 2>/dev/null; then
    say ">> Уже выполняется обновление, пропускаю"
    exit 0
fi
trap 'rmdir "$LOCK"' EXIT

cd "$REPO"
say ">> Ветка: $(git rev-parse --abbrev-ref HEAD)"
OLD=$(git rev-parse HEAD)
git fetch -q --tags 2>/dev/null || true   # теги релизов — для номера версии сервера
if ! git pull --ff-only -q; then
    # без обновления, но сторож ниже всё равно поднимет упавший сервер
    journal "git pull не удался (нет сети или локальные изменения) — работаю на текущей версии"
fi
NEW=$(git rev-parse HEAD)

RESTART=$FORCE
if [ "$OLD" != "$NEW" ]; then
    journal "обновление $(git --no-pager log --format=%h -1 "$OLD") -> $(git --no-pager log --oneline -1)"
    [ "$QUIET" = 1 ] || git --no-pager log --oneline "$OLD..$NEW"
    if ! git diff --quiet "$OLD" "$NEW" -- server/requirements.txt; then
        journal "изменились зависимости, обновляю venv"
        "$DIR/install.sh" >>"$JOURNAL" 2>&1
    fi
    # перезапуск нужен, только если менялась серверная часть
    git diff --quiet "$OLD" "$NEW" -- server || RESTART=1
fi

if [ -z "$(server_pids)" ]; then
    [ "$OLD" = "$NEW" ] && journal "сервер не работал — запускаю"
    RESTART=1
fi

if [ "$RESTART" = 0 ]; then
    if [ "$OLD" = "$NEW" ]; then
        say ">> Обновлений нет: $(git --no-pager log --oneline -1)"
    else
        say ">> Серверная часть не менялась — перезапуск не нужен"
    fi
    exit 0
fi

# Остановка: SIGTERM, сервер при этом сохраняет историю графиков
PIDS=$(server_pids)
if [ -n "$PIDS" ]; then
    say ">> Останавливаю сервер ($PIDS)"
    kill $PIDS
    for i in 1 2 3 4 5 6 7 8 9 10; do
        [ -z "$(server_pids)" ] && break
        sleep 1
    done
    PIDS=$(server_pids)
    [ -n "$PIDS" ] && kill -9 $PIDS
fi

say ">> Запускаю"
# trap '' HUP: сервер не завершится, когда закроется SSH-сессия, из которой его перезапустили
( trap '' HUP; exec "$DIR/run.sh" ) >"$LOG" 2>&1 &
sleep 4

if [ -n "$(server_pids)" ]; then
    journal "сервер работает: $(git --no-pager log --oneline -1)"
    [ "$QUIET" = 1 ] || tail -n 3 "$LOG"
else
    journal "ОШИБКА: сервер не запустился, см. $LOG"
    [ "$QUIET" = 1 ] || tail -n 20 "$LOG" >&2
    exit 1
fi
