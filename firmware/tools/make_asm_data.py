#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Генерация данных для ассемблерной прошивки (T-056, A07).

Создаёт firmware/asm/generated/:
  version/config strings + .equ (config.inc)
  i18n.bin (таблица переводов RU/EN/ES, отсортированная по FNV-1a)
  font_s/m/t.bin (VLW)
  ui_art_*.bin (массивы из include/ui_art.h)
  data.inc — include-файл ассемблера со всеми метками и .incbin.

Запускается из asm_build.py перед компиляцией. Сгенерированные файлы не
коммитятся (firmware/.gitignore), чтобы secrets.h не попал в репозиторий.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.dirname(HERE)
ASM = os.path.join(FW, "asm")
OUT = os.path.join(ASM, "generated", "")
INC = os.path.join(FW, "include")

sys.path.insert(0, HERE)
import version as version_mod  # noqa: E402


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError:
        return ""


def c_unescape(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            mp = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"'}
            if n in mp:
                out.append(mp[n])
                i += 2
                continue
            if n == "x" and i + 3 < len(s):
                out.append(chr(int(s[i + 2:i + 4], 16)))
                i += 4
                continue
        out.append(c)
        i += 1
    return "".join(out)


def asm_esc(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t")


def parse_defines(text):
    vals = {}
    for m in re.finditer(r'^\s*#define\s+([A-Za-z_]\w*)\s+("(?:[^"\\]|\\.)*"|[^\s/][^\n]*)', text, re.M):
        name, raw = m.group(1), m.group(2).strip()
        if raw.startswith('"') and raw.endswith('"'):
            vals[name] = ("str", c_unescape(raw[1:-1]))
        else:
            raw = re.sub(r'/\*.*?\*/', '', raw).strip()
            vals[name] = ("raw", raw)
    return vals


def write_bin(name, data):
    path = OUT + name
    with open(path, "wb") as f:
        f.write(data)
    return path


def parse_arrays(text):
    """Возвращает [(name, type, bytes)] для одномерных const uint8_t/uint16_t ... PROGMEM."""
    res = []
    pat = re.compile(r'const\s+(uint8_t|uint16_t)\s+(\w+)\s*\[\s*\]\s*PROGMEM\s*=\s*\{(.*?)\};', re.S)
    for m in pat.finditer(text):
        typ, name, body = m.group(1), m.group(2), m.group(3)
        nums = [int(x, 0) for x in re.findall(r'0[xX][0-9a-fA-F]+|\d+', body)]
        if typ == "uint8_t":
            data = bytes(x & 0xFF for x in nums)
        else:
            data = b"".join((x & 0xFFFF).to_bytes(2, "little") for x in nums)
        res.append((name, typ, data))
    return res


def build_i18n():
    rows = []
    path = os.path.join(HERE, "i18n.tsv")
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            ru, en, es = line.split("\t")
            h = 2166136261
            for b in ru.encode("utf-8"):
                h ^= b
                h = (h * 16777619) & 0xFFFFFFFF
            rows.append((h, ru, en, es))
    rows.sort(key=lambda r: r[0])
    table = bytearray()
    strings = bytearray()
    base = len(rows) * 16
    for h, ru, en, es in rows:
        offs = []
        for s in (en, es, ru):
            offs.append(base + len(strings))
            strings += s.encode("utf-8") + b"\0"
        table += h.to_bytes(4, "little")
        for o in offs:
            table += o.to_bytes(4, "little")
    write_bin("i18n.bin", bytes(table + strings))
    return len(rows)


def build_art():
    names = []
    for fn, prefix in [("ui_art.h", "art_")]:
        text = read(os.path.join(INC, fn))
        for name, typ, data in parse_arrays(text):
            write_bin(f"{prefix}{name}.bin", data)
            names.append((prefix + name, len(data)))
    return names


def build_fonts():
    names = []
    for fn in ("font_s", "font_m", "font_t"):
        text = read(os.path.join(INC, "fonts", fn + ".h"))
        if not text:
            continue
        m = re.search(r'const\s+uint8_t\s+' + fn + r'\s*\[\s*\]\s*PROGMEM\s*=\s*\{(.*?)\};', text, re.S)
        if not m:
            continue
        nums = [int(x, 0) for x in re.findall(r'0[xX][0-9a-fA-F]+|\d+', m.group(1))]
        data = bytes(x & 0xFF for x in nums)
        write_bin(fn + ".bin", data)
        ascent = re.search(rf'{fn}_ascent\s*=\s*(\d+)', text)
        height = re.search(rf'{fn}_height\s*=\s*(\d+)', text)
        names.append((fn, len(data), int(ascent.group(1)) if ascent else 0,
                      int(height.group(1)) if height else 0))
    return names


def main():
    os.makedirs(OUT, exist_ok=True)
    v = version_mod.info()
    defs = {}
    for fn in ("secrets.example.h", "secrets.h", "local.example.h", "local.h", "config.h"):
        defs.update(parse_defines(read(os.path.join(INC, fn))))

    lines = ["/* Автогенерация tools/make_asm_data.py — не править вручную. */"]
    lines.append(".section .irom0.text.generated, \"a\", @progbits")
    lines.append(".align 4")

    def emit_str(label, value):
        lines.append(f".global {label}")
        lines.append(f"{label}:")
        lines.append(f'    .asciz "{asm_esc(value)}"')

    emit_str("fw_version_str", v["version"])
    emit_str("fw_full_str", v["full"])
    emit_str("fw_branch_str", v["branch"])
    emit_str("fw_git_str", v["rev"])
    emit_str("fw_date_str", v["date"])
    for src, dst in [
        ("WIFI_SSID", "wifi_ssid_str"), ("WIFI_PASS", "wifi_pass_str"),
        ("SERVER_HOST", "server_host_str"), ("REBOOT_TOKEN", "reboot_token_str"),
        ("OTA_PASSWORD", "ota_password_str"), ("NTP_FALLBACK", "ntp_fallback_str"),
        ("BILL_PAY_URL", "bill_pay_url_str"),
    ]:
        kind, val = defs.get(src, ("str", ""))
        emit_str(dst, val if kind == "str" else "")
    emit_str("api_path_str", "/api/v1/clock")
    emit_str("firmware_name_str", "DIYClock/")

    equs = {
        "SERVER_PORT": 8080, "API_PATH": 0, "TZ_INFO": 0,
        "TFT_CS": 15, "TFT_DC": 0, "TFT_RST": 16, "TOUCH_CS": 4,
        "BMP_CS_PIN": 2, "DHT_PIN": 5, "BMP_USE_SPI": 1,
    }
    for k, val in defs.items():
        if k in equs and val[0] == "raw":
            try:
                equs[k] = int(val[1], 0)
            except ValueError:
                pass
    lines.append(f".equ I18N_COUNT, {build_i18n()}")
    tz = defs.get("TZ_INFO", ("str", "MSK-3"))
    emit_str("tz_info_str", tz[1] if tz[0] == "str" else "MSK-3")
    for k, val in sorted(equs.items()):
        if k in ("API_PATH", "TZ_INFO"):
            continue
        lines.append(f".equ {k}, {val}")

    art_names = build_art()
    for name, size in art_names:
        lines.append(f".global {name}")
        lines.append(f".align 4")
        lines.append(f"{name}:")
        lines.append(f'    .incbin "{OUT}{name}.bin"')
    font_names = build_fonts()
    for name, size, ascent, height in font_names:
        lines.append(f".equ {name}_ascent, {ascent}")
        lines.append(f".equ {name}_height, {height}")
        lines.append(f".global {name}")
        lines.append(".align 4")
        lines.append(f"{name}:")
        lines.append(f'    .incbin "{OUT}{name}.bin"')

    lines.append(".global i18n_table")
    lines.append(".align 4")
    lines.append("i18n_table:")
    lines.append(f'    .incbin "{OUT}i18n.bin"')

    with open(OUT + "data.inc", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    # data.inc не отслеживается SCons как зависимость: обновляем mtime data.S,
    # чтобы изменённые config/secrets/i18n/шрифты гарантированно попали в сборку.
    try:
        os.utime(os.path.join(ASM, "data.S"), None)
    except OSError:
        pass
    print(f"make_asm_data: art={len(art_names)} fonts={len(font_names)} -> asm/generated")


if __name__ == "__main__":
    main()
