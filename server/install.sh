#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# Создаёт venv рядом со скриптом и ставит зависимости.
# Повторный запуск безопасен: обновит зависимости в существующем venv.
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"
VENV="$DIR/venv"

command -v python3 >/dev/null || { echo "python3 не найден" >&2; exit 1; }

if [ ! -x "$VENV/bin/python" ]; then
    echo ">> Создаю venv: $VENV"
    if ! python3 -m venv "$VENV" 2>/dev/null; then
        # На OpenWrt часто нет ensurepip: делаем venv без своего pip,
        # pip берётся системный (пакет python3-pip), ставит всё в venv
        echo ">> ensurepip недоступен, создаю venv без pip"
        rm -rf "$VENV"
        python3 -m venv --without-pip --system-site-packages "$VENV"
    fi
fi

"$VENV/bin/python" -m pip --version >/dev/null 2>&1 || {
    echo "pip недоступен. На OpenWrt: opkg install python3-pip" >&2
    exit 1
}

# Если под платформу нет готовых колёс, ставим чистый Python без сборки C-расширений
export AIOHTTP_NO_EXTENSIONS=1 MULTIDICT_NO_EXTENSIONS=1 YARL_NO_EXTENSIONS=1 \
       FROZENLIST_NO_EXTENSIONS=1 PROPCACHE_NO_EXTENSIONS=1

echo ">> Ставлю зависимости"
"$VENV/bin/python" -m pip install --no-cache-dir -r "$DIR/requirements.txt"

if [ ! -f "$DIR/server.conf" ]; then
    cp "$DIR/server.conf.example" "$DIR/server.conf"
    chmod 600 "$DIR/server.conf"
    echo ">> Создан $DIR/server.conf — впишите логин и пароль"
fi

echo ">> Готово. Запуск: $DIR/run.sh"
