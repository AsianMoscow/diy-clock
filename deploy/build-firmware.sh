#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# Сборка прошивки для OTA на VPS: git pull dev -> pio run -e usb -> /var/lib/diy-clock/firmware/.
# Запускается по webhook (deploy/hook_server.py) или вручную от opencode.
# Успешная сборка атомарно заменяет firmware.bin, espota.py, version и sha;
# sha пишется последним — его появление означает, что сборка готова.
set -e

REPO="${CLOCK_REPO:-/opt/projects/diy-clock}"
OUT="${CLOCK_FW_DIR:-/var/lib/diy-clock/firmware}"
LOGDIR="${CLOCK_LOG_DIR:-/var/lib/diy-clock}"
PIO="${PIO_BIN:-/home/opencode/.platformio/penv/bin/pio}"
ESPOTA_DIR="${ESPOTA_DIR:-/home/opencode/.platformio/packages/framework-arduinoespressif8266/tools}"

say() { echo "$(date '+%F %T') $*"; }

cd "$REPO"
BRANCH=$(git rev-parse --abbrev-ref HEAD)
[ "$BRANCH" = "dev" ] || { say "ОШИБКА: ветка $BRANCH, нужна dev"; exit 1; }

say ">> git pull origin dev"
git fetch -q origin dev
git pull -q --ff-only origin dev

# Метки коммита фиксируем ДО сборки: если дерево изменится во время pio run,
# бинарник нельзя подписывать чужим SHA/версией. После сборки сверяем и при
# расхождении ничего не публикуем.
SHA=$(git rev-parse HEAD)
VER=$(tr -d ' \r\n' < firmware/VERSION)
say ">> сборка $VER ($SHA)"

[ -f firmware/include/secrets.h ] || { say "ОШИБКА: нет firmware/include/secrets.h"; exit 1; }

say ">> pio run -e usb"
mkdir -p "$LOGDIR"
if ! ( cd firmware && "$PIO" run -e usb ) >"$LOGDIR/pio.log" 2>&1; then
    say "ОШИБКА сборки, последние строки:"
    tail -n 15 "$LOGDIR/pio.log"
    exit 1
fi

AFTER_SHA=$(git rev-parse HEAD)
AFTER_VER=$(tr -d ' \r\n' < firmware/VERSION)
if [ "$AFTER_SHA" != "$SHA" ] || [ "$AFTER_VER" != "$VER" ] || ! git diff --quiet "$SHA" -- firmware; then
    say "ОШИБКА: дерево изменилось во время сборки (HEAD $SHA -> $AFTER_SHA, VERSION $VER -> $AFTER_VER), сборка не опубликована"
    exit 1
fi

ESPOTA=$(find "$ESPOTA_DIR" -maxdepth 2 -name espota.py | head -n 1)
[ -n "$ESPOTA" ] || { say "ОШИБКА: espota.py не найден в $ESPOTA_DIR"; exit 1; }

mkdir -p "$OUT"
cp firmware/.pio/build/usb/firmware.bin "$OUT/firmware.bin.tmp"
cp "$ESPOTA" "$OUT/espota.py.tmp"
printf '%s\n' "$VER" >"$OUT/version.tmp"
printf '%s\n' "$SHA" >"$OUT/sha.tmp"
mv "$OUT/firmware.bin.tmp" "$OUT/firmware.bin"
mv "$OUT/espota.py.tmp" "$OUT/espota.py"
mv "$OUT/version.tmp" "$OUT/version"
mv "$OUT/sha.tmp" "$OUT/sha"
say ">> готово: $VER ($SHA)"
