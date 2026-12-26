# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Сборка ассемблерной прошивки ESP8266 (T-056, A02).

Подключается в platformio.ini как pre-скрипт. Компилирует только файлы из
firmware/asm и линкует их с разрешёнными SDK/ROM-библиотеками. C/C++-код
проекта в сборку не попадает. Готовый firmware.bin формируется тем же
форматом, что и раньше (eboot + app, 4 МБ D1 mini), чтобы сохранить контракт
deploy/build-firmware.sh.

До этапа A11 используется eboot.elf из пакета framework-arduinoespressif8266
как временный загрузчик; сам загрузчик будет заменён в A11.
"""
import os
import subprocess
import sys

from SCons.Script import Builder, DefaultEnvironment

env = DefaultEnvironment()
platform = env.PioPlatform()

FRAMEWORK_DIR = platform.get_package_dir("framework-arduinoespressif8266")
TOOLCHAIN_DIR = platform.get_package_dir("toolchain-xtensa")
if not FRAMEWORK_DIR or not TOOLCHAIN_DIR:
    raise RuntimeError("Не найдены пакеты espressif8266/toolchain-xtensa")


def _elf2bin(target, source, env):
    """Собирает firmware.bin из ELF без C/C++-рантайма проекта."""
    script = os.path.join(FRAMEWORK_DIR, "tools", "elf2bin.py")
    eboot = os.path.join(FRAMEWORK_DIR, "bootloaders", "eboot", "eboot.elf")
    bin_path = os.path.join(TOOLCHAIN_DIR, "bin")
    cmd = [
        os.environ.get("PYTHONEXE", "python3"),
        script,
        "--eboot", eboot,
        "--app", str(source[0]),
        "--flash_mode", "dio",
        "--flash_freq", "40",
        "--flash_size", "4M",
        "--path", bin_path,
        "--out", str(target[0]),
    ]
    subprocess.run(cmd, check=True)


env.Append(BUILDERS={"ElfToBin": Builder(action=_elf2bin, suffix=".bin")})
PROJECT_DIR = env.subst("$PROJECT_DIR")
subprocess.run([sys.executable, os.path.join(PROJECT_DIR, "tools", "make_asm_data.py")], check=True)
# data.o зависит от .incbin-файлов, которых SCons не видит: пересобираем всегда.
_data_o = os.path.join(env.subst("$BUILD_DIR"), "src", "data.o")
if os.path.exists(_data_o):
    os.remove(_data_o)

env.Append(ASFLAGS=["-mlongcalls", "-mtext-section-literals", "-I" + os.path.join(PROJECT_DIR, "asm"), "-Wa,-I" + os.path.join(PROJECT_DIR, "asm")])
env.Append(LINKFLAGS=[
    "-nostdlib",
    "-Os",
    "-Wl,--no-check-sections",
    "-Wl,-static",
    "-Wl,--gc-sections",
])
