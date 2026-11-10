#!/bin/bash
# Обновление сервера часов на хостинге:
#   git pull -> зависимости (если менялся requirements.txt) -> перезапуск службы.
# Сам — раз в 5 минут (таймер diy-clock-update.timer). Вручную:
#   diy-clock-update        обновить, если есть что
#   diy-clock-update -f     перезапустить, даже если обновлений нет
#   -q                      тихо (для таймера): пишет только в журнал
#                           journalctl -u diy-clock-update
set -eo pipefail

SVC=diy-clock
DIR="$(dirname "$(readlink -f "$0")")"     # .../server/host
S="$(cd "$DIR/.." && pwd)"                 # .../server
APP="$(cd "$S/.." && pwd)"

FORCE=0
QUIET=0
for a in "$@"; do
    case "$a" in
        -f) FORCE=1 ;;
        -q) QUIET=1 ;;
    esac
done
say() { echo ">> $*"; }     # из таймера — в journalctl -u diy-clock-update

[ "$(id -u)" = 0 ] || { echo "нужен root: sudo diy-clock-update" >&2; exit 1; }

# Один запуск за раз (таймер и ручной вызов могут совпасть)
exec 9>/run/diy-clock-update.lock
flock -n 9 || { say "обновление уже идёт"; exit 0; }

export GIT_TERMINAL_PROMPT=0
git_app() { git -C "$APP" -c safe.directory="$APP" "$@"; }

changed=0
if [ -d "$APP/.git" ]; then
    before=$(git_app rev-parse HEAD)
    if ! git_app pull --ff-only -q 2>/tmp/diy-clock-update.err; then
        say "git pull не удался: $(tr '\n' ' ' </tmp/diy-clock-update.err)"
    fi
    git_app fetch --tags -q 2>/dev/null || true
    after=$(git_app rev-parse HEAD)
    if [ "$before" != "$after" ]; then
        say "обновлено: ${before:0:7} -> ${after:0:7} $(git_app log -1 --format=%s)"
        git_app -c diff.renames=false diff --quiet "$before" "$after" -- server || changed=1
    fi
else
    [ "$QUIET" = 1 ] || echo ">> установлено из архива — с GitHub не обновляется (запустите install.sh с токеном)"
fi

chmod 755 "$S"/*.sh "$S"/host/*.sh 2>/dev/null || true

# Зависимости — только если поменялся requirements.txt
want=$(sha256sum "$S/requirements.txt" | cut -d' ' -f1)
have=$(cat "$S/venv/.requirements.sha" 2>/dev/null || true)
if [ "$want" != "$have" ]; then
    say "ставлю зависимости"
    [ -x "$S/venv/bin/python" ] || python3 -m venv "$S/venv"
    "$S/venv/bin/pip" install -q -r "$S/requirements.txt"
    echo "$want" >"$S/venv/.requirements.sha"
    changed=1
fi

if [ "$changed" = 1 ] || [ "$FORCE" = 1 ]; then
    systemctl daemon-reload 9>&-
    systemctl restart "$SVC" 9>&-
    say "сервер перезапущен ($(git_app rev-parse --short HEAD 2>/dev/null || echo архив))"
elif ! systemctl is-active -q "$SVC"; then
    systemctl start "$SVC" 9>&-
    say "сервер не работал — запущен"
else
    [ "$QUIET" = 1 ] || echo ">> обновлений нет, сервер работает"
fi
