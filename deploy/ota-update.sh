#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# OTA-обновление часов с VPS (запускается таймером systemd на RPi ota-relay раз в минуту).
# Спрашивает у VPS последнюю опубликованную сборку; если SHA изменился — скачивает firmware.bin и
# espota.py, шьёт часы по OTA и запоминает SHA. Повторно тот же SHA не шьёт.
set -e

URL="${OTA_URL:-https://clock.example.com}"  # укажите адрес своего сервера
TOKEN_FILE="${OTA_TOKEN_FILE:-/etc/diy-clock/ota.token}"
STATE_DIR="${OTA_STATE_DIR:-/var/lib/diy-clock-ota}"
HOST="${OTA_HOST:-ESP8266-Clock-Display.lan}"
PORT="${OTA_PORT:-8266}"

say() { echo "$(date '+%F %T') $*"; }

mkdir -p "$STATE_DIR"
exec 9>"$STATE_DIR/lock"
if ! flock -n 9; then say "уже выполняется — пропускаю"; exit 0; fi

TOKEN=$(cat "$TOKEN_FILE")
API=$(curl -fsS --max-time 20 -H "X-OTA-Token: $TOKEN" "$URL/ota/latest") || { say "VPS недоступен"; exit 0; }
SHA=$(printf '%s' "$API" | python3 -c 'import sys,json; print(json.load(sys.stdin)["sha"])')
VER=$(printf '%s' "$API" | python3 -c 'import sys,json; print(json.load(sys.stdin)["version"])')
LAST=$(cat "$STATE_DIR/sha" 2>/dev/null || true)
if [ "$SHA" = "$LAST" ]; then
    exit 0
fi

say "новая сборка $VER ($SHA), шью $HOST:$PORT"
curl -fsS --max-time 120 -H "X-OTA-Token: $TOKEN" -o "$STATE_DIR/firmware.bin" "$URL/ota/firmware.bin"
curl -fsS --max-time 30 -H "X-OTA-Token: $TOKEN" -o "$STATE_DIR/espota.py" "$URL/ota/espota.py"
if timeout 180 python3 "$STATE_DIR/espota.py" -i "$HOST" -p "$PORT" -f "$STATE_DIR/firmware.bin" \
        >>"$STATE_DIR/ota.log" 2>&1; then
    printf '%s\n' "$SHA" >"$STATE_DIR/sha"
    say "прошито: $VER ($SHA)"
else
    say "ОШИБКА OTA, попробую в следующий запуск"
    exit 1
fi
