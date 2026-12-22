#!/usr/bin/env python3
"""Показывает крупнейшие статические объекты RAM в прошивке ESP8266."""
import subprocess
import sys
from pathlib import Path

NM = Path.home() / ".platformio/packages/toolchain-xtensa/bin/xtensa-lx106-elf-nm"
ELF = Path(__file__).resolve().parents[1] / "firmware/.pio/build/usb/firmware.elf"

if not ELF.exists():
    sys.exit(f"Нет файла {ELF}: сначала соберите pio run -e usb")
out = subprocess.check_output([str(NM), "-S", "--radix=d", "-C", str(ELF)], text=True)
rows = []
for line in out.splitlines():
    parts = line.split(None, 3)
    if len(parts) == 4 and parts[2] in ("B", "b", "D", "d"):
        rows.append((int(parts[1]), parts[2], parts[0], parts[3]))
total = sum(r[0] for r in rows)
print(f"Статические данные: {total} байт (NOLOAD), объектов: {len(rows)}")
for size, kind, addr, name in sorted(rows, reverse=True)[:25]:
    print(f"{size:7d}  {kind}  {addr}  {name}")
