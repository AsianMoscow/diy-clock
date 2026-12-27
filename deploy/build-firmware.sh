#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# Сборка прошивки на VPS: deploy/build-firmware.sh <dev|main>.
# dev  — только сборка и артефакты в /var/lib/diy-clock/builds/dev/artifact.
# main — сборка и публикация в /var/lib/diy-clock/firmware/ для автоматической OTA.
# Результат каждой сборки дописывается в BUILD.md ветки dev (служебный коммит [skip build]).
set -eu

HOMEDIR="${HOME:-$(getent passwd "$(id -u)" 2>/dev/null | cut -d: -f6)}"
REPO="${CLOCK_REPO:-$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)}"
OUT="${CLOCK_FW_DIR:-/var/lib/diy-clock/firmware}"
LOGDIR="${CLOCK_LOG_DIR:-/var/lib/diy-clock}"
BUILD_ROOT="${CLOCK_BUILD_ROOT:-/var/lib/diy-clock/builds}"
PIO="${PIO_BIN:-$HOMEDIR/.platformio/penv/bin/pio}"
ESPOTA_DIR="${ESPOTA_DIR:-$HOMEDIR/.platformio/packages/framework-arduinoespressif8266/tools}"
BRANCH="${1:-dev}"

case "$BRANCH" in
    dev|main) ;;
    *) echo "$(date '+%F %T') ОШИБКА: ветка '$BRANCH', нужна dev или main"; exit 1 ;;
esac

say() { echo "$(date '+%F %T') $*"; }
SLUG="$BRANCH"
WT="$BUILD_ROOT/$SLUG/src"
ART="$BUILD_ROOT/$SLUG/artifact"
REPORT_WT="$BUILD_ROOT/report"
BUILD_LOG="$LOGDIR/pio-$BRANCH.log"
mkdir -p "$LOGDIR" "$BUILD_ROOT" "$ART"

# Отдельная рабочая копия ветки: central-репозиторий занят production-сервером.
git -C "$REPO" fetch -q origin "$BRANCH"
git -C "$REPO" worktree prune
if [ ! -e "$WT/.git" ]; then
    say ">> создаю рабочую копию $BRANCH: $WT"
    git -C "$REPO" worktree add -q --detach "$WT" "origin/$BRANCH"
else
    git -C "$WT" fetch -q origin "$BRANCH"
    git -C "$WT" checkout -q --detach "origin/$BRANCH"
    git -C "$WT" reset -q --hard "origin/$BRANCH"
    git -C "$WT" clean -q -fd -e firmware/.pio -e firmware/include/secrets.h -e firmware/include/local.h
fi
[ -f "$WT/firmware/include/secrets.h" ] || cp "$REPO/firmware/include/secrets.h" "$WT/firmware/include/secrets.h"
if [ -f "$REPO/firmware/include/local.h" ] && [ ! -f "$WT/firmware/include/local.h" ]; then
    cp "$REPO/firmware/include/local.h" "$WT/firmware/include/local.h"
fi

SHA=$(git -C "$WT" rev-parse HEAD)
SHA_SHORT=$(printf '%s' "$SHA" | cut -c1-12)
VER=$(tr -d ' \r\n' < "$WT/firmware/VERSION")
if [ "$BRANCH" = "main" ]; then VER_FULL="$VER"; else VER_FULL="$VER-dev"; fi
say ">> сборка $BRANCH $VER_FULL ($SHA_SHORT)"

# BUILD.md: общий журнал на ветке dev. Служебный коммит не запускает повторную сборку.
report() {
    rc="$1"; detail="$2"
    ram=$(grep -E '^RAM:' "$BUILD_LOG" 2>/dev/null | tail -n 1 | sed 's/^[^:]*: *//' || true)
    flash=$(grep -E '^Flash:' "$BUILD_LOG" 2>/dev/null | tail -n 1 | sed 's/^[^:]*: *//' || true)
    [ -n "$ram" ] || ram="—"
    [ -n "$flash" ] || flash="—"
    mode="только сборка"
    [ "$BRANCH" = "main" ] && mode="сборка + OTA"
    [ "$rc" -eq 0 ] && status="успешно" || status="ошибка"
    git -C "$REPO" worktree prune
    if [ ! -e "$REPORT_WT/.git" ]; then
        git -C "$REPO" worktree add -q --detach "$REPORT_WT" origin/dev || true
    fi
    if [ -e "$REPORT_WT/.git" ]; then
        git -C "$REPORT_WT" fetch -q origin dev
        git -C "$REPORT_WT" checkout -q --detach origin/dev
        git -C "$REPORT_WT" reset -q --hard origin/dev
        python3 - "$REPORT_WT/BUILD.md" "$BRANCH" "$VER_FULL" "$SHA_SHORT" \
            "$(date '+%F %T')" "$status" "$mode" "$ram" "$flash" "$detail" <<'PY'
import sys
from pathlib import Path
path, branch, ver, sha, when, status, mode, ram, flash, detail = sys.argv[1:]
p = Path(path)
head = "# Результаты сборок\n\nОбновляется автоматически после push в `dev` и `main`.\n\n"
head += "| Время | Ветка | Версия | Коммит | Итог | Режим | RAM | Flash | Примечание |\n"
head += "| --- | --- | --- | --- | --- | --- | --- | --- | --- |"
text = p.read_text(encoding="utf-8") if p.exists() else head + "\n"
if "| Время |" not in text:
    text = head + "\n"
lines = [ln for ln in text.splitlines() if ln.startswith("| ")]
rows = lines[2:] if len(lines) >= 2 else []
detail = " ".join(detail.replace("|", "/").split())[:240] or "—"
row = f"| {when} | {branch} | {ver} | {sha} | {status} | {mode} | {ram} | {flash} | {detail} |"
rows = [row] + rows[:19]
p.write_text(head + "\n" + "\n".join(rows) + "\n", encoding="utf-8")
PY
        git -C "$REPORT_WT" add BUILD.md
        git -C "$REPORT_WT" -c user.name="DIY Clock Build" -c user.email="diy-clock@localhost" \
            commit -q -m "Сборка $BRANCH $VER_FULL: $status [skip build]" -- BUILD.md || true
        git -C "$REPORT_WT" push -q origin HEAD:refs/heads/dev \
            || say "ПРЕДУПРЕЖДЕНИЕ: BUILD.md не отправлен в origin/dev"
        # Обновляем локальную копию, если production-репозиторий сейчас на dev.
        if [ "$(git -C "$REPO" rev-parse --abbrev-ref HEAD 2>/dev/null || true)" = "dev" ]; then
            git -C "$REPO" fetch -q origin dev || true
            git -C "$REPO" merge --ff-only -q origin/dev >/dev/null 2>&1 || true
        fi
    fi
}

say ">> pio run -e usb"
if ! ( cd "$WT/firmware" && FW_BRANCH="$BRANCH" "$PIO" run -e usb ) >"$BUILD_LOG" 2>&1; then
    detail=$(grep -E 'error:|Error|ОШИБКА' "$BUILD_LOG" | tail -n 1 || true)
    say "ОШИБКА сборки $BRANCH, последние строки:"
    tail -n 15 "$BUILD_LOG"
    report 1 "$detail"
    exit 1
fi

AFTER_SHA=$(git -C "$WT" rev-parse HEAD)
AFTER_VER=$(tr -d ' \r\n' < "$WT/firmware/VERSION")
if [ "$AFTER_SHA" != "$SHA" ] || [ "$AFTER_VER" != "$VER" ] || ! git -C "$WT" diff --quiet "$SHA" -- firmware; then
    say "ОШИБКА: дерево изменилось во время сборки, сборка не опубликована"
    report 1 "дерево изменилось во время сборки"
    exit 1
fi

ESPOTA=$(find "$ESPOTA_DIR" -maxdepth 2 -name espota.py | head -n 1)
[ -n "$ESPOTA" ] || { report 1 "espota.py не найден"; say "ОШИБКА: espota.py не найден"; exit 1; }

# Dev-сборка остаётся отдельным артефактом; OTA-каталог обновляет только main.
cp "$WT/firmware/.pio/build/usb/firmware.bin" "$ART/firmware.bin.tmp"
cp "$ESPOTA" "$ART/espota.py.tmp"
printf '%s\n' "$VER" >"$ART/version.tmp"
printf '%s\n' "$SHA" >"$ART/sha.tmp"
mv "$ART/firmware.bin.tmp" "$ART/firmware.bin"
mv "$ART/espota.py.tmp" "$ART/espota.py"
mv "$ART/version.tmp" "$ART/version"
mv "$ART/sha.tmp" "$ART/sha"

if [ "$BRANCH" = "main" ]; then
    mkdir -p "$OUT"
    cp "$ART/firmware.bin" "$OUT/firmware.bin.tmp"
    cp "$ART/espota.py" "$OUT/espota.py.tmp"
    cp "$ART/version" "$OUT/version.tmp"
    cp "$ART/sha" "$OUT/sha.tmp"
    mv "$OUT/firmware.bin.tmp" "$OUT/firmware.bin"
    mv "$OUT/espota.py.tmp" "$OUT/espota.py"
    mv "$OUT/version.tmp" "$OUT/version"
    mv "$OUT/sha.tmp" "$OUT/sha"
    say ">> main опубликован для OTA: $VER ($SHA_SHORT)"
else
    say ">> dev собран без OTA: $VER_FULL ($SHA_SHORT), артефакты в $ART"
fi

report 0 "артефакты: $ART"
say ">> готово: $BRANCH $VER_FULL ($SHA)"
