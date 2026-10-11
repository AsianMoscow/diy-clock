"""Версия прошивки и счётчик сборок.

Подключается в platformio.ini как  extra_scripts = pre:tools/version.py
и перед каждой сборкой генерирует include/build_info.h.

- Версия (major.minor.patch) берётся из файла VERSION — меняйте её руками при релизах.
- Номер сборки растёт автоматически, но только когда реально изменились исходники
  (src/, include/, platformio.ini). Повторная сборка без изменений номер не тратит.
- Состояние хранится в version_state.json — его стоит коммитить вместе с кодом.

Можно запустить и вручную: python tools/version.py
"""
import datetime
import hashlib
import json
import os
import subprocess

try:
    Import("env")  # noqa: F821 — запуск из PlatformIO (SCons)
    PROJECT = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

HEADER = os.path.join(PROJECT, "include", "build_info.h")
STATE = os.path.join(PROJECT, "version_state.json")
SKIP = {os.path.normpath(HEADER)}


def sources_hash():
    h = hashlib.sha1()
    paths = [os.path.join(PROJECT, "platformio.ini"), os.path.join(PROJECT, "VERSION")]
    for sub in ("src", "include"):
        for root, _, files in os.walk(os.path.join(PROJECT, sub)):
            paths += [os.path.join(root, f) for f in files]
    for p in sorted(paths):
        if os.path.normpath(p) in SKIP or not os.path.isfile(p):
            continue
        h.update(os.path.relpath(p, PROJECT).replace("\\", "/").encode())
        with open(p, "rb") as f:
            h.update(f.read())
    return h.hexdigest()


def git_rev():
    try:
        out = subprocess.run(["git", "describe", "--always", "--dirty"], cwd=PROJECT,
                             capture_output=True, text=True, timeout=5)
        return out.stdout.strip() or "nogit"
    except Exception:
        return "nogit"


def main():
    with open(os.path.join(PROJECT, "VERSION"), encoding="utf-8") as f:
        version = f.read().strip()

    state = {"build": 0, "hash": ""}
    if os.path.exists(STATE):
        with open(STATE, encoding="utf-8") as f:
            state.update(json.load(f))

    digest = sources_hash()
    if digest == state["hash"] and os.path.exists(HEADER):
        print(f"[version] {version}+{state['build']} (без изменений)")
        return

    state["build"] += 1
    state["hash"] = digest
    state["version"] = version
    with open(STATE, "w", encoding="utf-8") as f:
        json.dump(state, f, indent=2, ensure_ascii=False)
        f.write("\n")

    build = state["build"]
    date = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    with open(HEADER, "w", encoding="utf-8") as f:
        f.write("// Генерируется tools/version.py при сборке — не редактировать\n#pragma once\n\n")
        f.write(f'#define FW_VERSION   "{version}"\n')
        f.write(f"#define FW_BUILD     {build}\n")
        f.write(f'#define FW_FULL      "{version}+{build}"\n')
        f.write(f'#define FW_GIT       "{git_rev()}"\n')
        f.write(f'#define FW_DATE      "{date}"\n')
    print(f"[version] {version}+{build} — новая сборка")


main()
