"""Автоматическая версия прошивки — из git.

Подключается в platformio.ini как  extra_scripts = pre:tools/version.py
и перед каждой сборкой генерирует include/build_info.h.

- Версия (major.minor.patch) — самый свежий тег релиза vX.Y.Z в репозитории.
  Теги ставит release.ps1 при выпуске релиза — руками ничего менять не нужно.
- Номер сборки — число коммитов в текущей ветке (git rev-list --count HEAD):
  растёт с каждым коммитом, одинаков на любом компьютере, ничего не надо коммитить.
- Сборка ровно на теге релиза — «чистая» версия без номера: 2.9.0.
  Сборка с незакоммиченными правками помечается звёздочкой: 2.9.0+31*.
- Без git (например, из zip-архива) версия берётся из файла VERSION.

Можно запустить и вручную: python tools/version.py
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
TAG_RE = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")


def git(*args):
    try:
        out = subprocess.run(["git", *args], cwd=PROJECT, capture_output=True, text=True,
                             encoding="utf-8", timeout=10)
        return out.stdout.strip() if out.returncode == 0 else None
    except Exception:
        return None


def latest_tag():
    """Самый старший тег vX.Y.Z во всём репозитории (релизы живут в main, а собираем часто из dev)."""
    tags = git("tag", "-l", "v*")
    best = None
    for t in (tags or "").split():
        m = TAG_RE.match(t)
        if m:
            key = tuple(int(x) for x in m.groups())
            if best is None or key > best[0]:
                best = (key, t)
    return best[1] if best else None


def file_version():
    try:
        with open(os.path.join(PROJECT, "VERSION"), encoding="utf-8") as f:
            return f.read().strip() or "0.0.0"
    except OSError:
        return "0.0.0"


def info():
    tag = latest_tag()
    count = git("rev-list", "--count", "HEAD")
    if tag is None or count is None:                      # нет git или тегов
        return {"version": file_version(), "build": 0, "full": file_version(),
                "rev": "nogit", "dirty": 0, "date": ""}
    version = tag[1:]
    build = int(count)
    dirty = 1 if git("status", "--porcelain", "--untracked-files=no") else 0
    exact = git("tag", "--points-at", "HEAD") or ""
    release = tag in exact.split() and not dirty
    full = version if release else f"{version}+{build}{'*' if dirty else ''}"
    return {"version": version, "build": build, "full": full,
            "rev": git("rev-parse", "--short", "HEAD") or "nogit", "dirty": dirty,
            "date": git("log", "-1", "--format=%cd", "--date=format:%Y-%m-%d %H:%M") or ""}


def main():
    v = info()
    text = ("// Генерируется tools/version.py при сборке — не редактировать\n#pragma once\n\n"
            f'#define FW_VERSION   "{v["version"]}"\n'
            f'#define FW_BUILD     {v["build"]}\n'
            f'#define FW_FULL      "{v["full"]}"\n'
            f'#define FW_GIT       "{v["rev"]}"\n'
            f'#define FW_DIRTY     {v["dirty"]}\n'
            f'#define FW_DATE      "{v["date"]}"\n')
    old = None
    if os.path.exists(HEADER):
        with open(HEADER, encoding="utf-8") as f:
            old = f.read()
    if old != text:                       # не трогаем файл без нужды — иначе лишняя перекомпиляция
        with open(HEADER, "w", encoding="utf-8") as f:
            f.write(text)
    print(f"[version] {v['full']} ({v['rev']})")


main()
