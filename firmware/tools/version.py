# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Версия прошивки — из файла VERSION.

Подключается в platformio.ini как  extra_scripts = pre:tools/version.py
и перед каждой сборкой генерирует include/build_info.h.

- Базовая версия X.Y.Z лежит в firmware/VERSION и поднимается каждым коммитом
  (шаг выбирает агент: patch — исправления и документация, minor — новая возможность,
  major — несовместимые изменения).
- Суффикс зависит от ветки: dev, feature/* и прочие (кроме main) получают -dev
  («3.6.1-dev»), ветка test — -test («3.6.1-test»), ветка fix — -fix («3.6.1-fix»).
  На main версия чистая: «3.6.1».
- Без git (сборка из архива) версия берётся из VERSION как есть.

Можно запустить вручную: python tools/version.py
"""
import os
import re
import subprocess

try:
    Import("env")  # noqa: F821 — запуск из PlatformIO (SCons)
    PROJECT = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

HEADER = os.path.join(PROJECT, "include", "build_info.h")
VER_RE = re.compile(r"^\d+\.\d+\.\d+$")


def git(*args):
    try:
        out = subprocess.run(["git", *args], cwd=PROJECT, capture_output=True, text=True,
                             encoding="utf-8", timeout=10)
        return out.stdout.strip() if out.returncode == 0 else None
    except Exception:
        return None


def file_version():
    try:
        with open(os.path.join(PROJECT, "VERSION"), encoding="utf-8") as f:
            v = f.read().strip()
    except OSError:
        return "0.0.0"
    return v if VER_RE.match(v) else "0.0.0"


def branch():
    """Ветка сборки: FW_BRANCH (для изолированной сборки) или текущая ветка git."""
    forced = os.environ.get("FW_BRANCH", "").strip()
    if forced:
        return forced
    b = git("rev-parse", "--abbrev-ref", "HEAD") or ""
    return "" if b == "HEAD" else b


def suffix(br):
    """Суффикс версии по ветке: main — пусто, test — -test, fix — -fix, остальные — -dev."""
    if not br or br in ("main", "HEAD"):
        return ""
    if br in ("test", "fix"):
        return f"-{br}"
    return "-dev"


def info():
    base = file_version()
    br = branch()
    full = f"{base}{suffix(br)}"
    return {"version": base, "full": full, "branch": br or "nogit",
            "rev": git("rev-parse", "--short", "HEAD") or "nogit",
            "date": git("log", "-1", "--format=%cd", "--date=format:%Y-%m-%d %H:%M") or ""}


def main():
    v = info()
    text = ("// Генерируется tools/version.py при сборке — не редактировать\n#pragma once\n\n"
            f'#define FW_VERSION   "{v["version"]}"\n'
            f'#define FW_FULL      "{v["full"]}"\n'
            f'#define FW_GIT       "{v["rev"]}"\n'
            f'#define FW_DATE      "{v["date"]}"\n')
    old = None
    if os.path.exists(HEADER):
        with open(HEADER, encoding="utf-8") as f:
            old = f.read()
    if old != text:                       # не трогаем файл без нужды — иначе лишняя перекомпиляция
        with open(HEADER, "w", encoding="utf-8") as f:
            f.write(text)
    print(f"[version] {v['full']} ({v['branch']} {v['rev']})")


main()
