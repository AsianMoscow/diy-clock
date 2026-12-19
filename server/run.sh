#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# Запуск бэкенда часов из venv. Подходит для автозагрузки:
# процесс остаётся на переднем плане, логи идут в stdout/stderr.
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"
VENV="$DIR/venv"
CONF="${CLOCK_SERVER_CONF:-$DIR/server.conf}"

[ -x "$VENV/bin/python" ] || { echo "venv не найден, запустите $DIR/install.sh" >&2; exit 1; }
[ -f "$CONF" ] || { echo "нет конфига $CONF (см. server.conf.example)" >&2; exit 1; }

set -a
. "$CONF"
set +a

export PYTHONUNBUFFERED=1
exec "$VENV/bin/python" "$DIR/server.py"
