#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Собирает таблицу переводов интерфейса часов из tools/i18n.tsv.

Формат TSV: ключ (русская строка) <TAB> английский <TAB> испанский.
Результат — include/core/i18n_table.h, записи отсортированы по хешу FNV-1a.
Запуск из папки firmware: python tools/make_i18n.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "i18n.tsv")
OUT = os.path.join(HERE, "..", "include", "core", "i18n_table.h")


def fnv1a(s: str) -> int:
    h = 2166136261
    for b in s.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def cstr(s: str) -> str:
    out = []
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return '"' + "".join(out) + '"'


def main():
    rows = []
    seen = {}
    with open(SRC, encoding="utf-8") as f:
        for lineno, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            parts = line.split("\t")
            if len(parts) != 3:
                raise SystemExit(f"{SRC}:{lineno}: нужно 3 колонки (ru, en, es)")
            ru, en, es = parts
            if not ru or not en or not es:
                raise SystemExit(f"{SRC}:{lineno}: пустой перевод")
            if max(len(en.encode("utf-8")), len(es.encode("utf-8"))) > 191:
                raise SystemExit(f"{SRC}:{lineno}: перевод длиннее 191 байта")
            h = fnv1a(ru)
            if ru in seen:
                raise SystemExit(f"{SRC}:{lineno}: дубликат ключа {ru!r}")
            seen[ru] = h
            rows.append((h, ru, en, es))
    rows.sort(key=lambda r: r[0])
    for i in range(1, len(rows)):
        if rows[i][0] == rows[i - 1][0]:
            raise SystemExit(
                f"коллизия хешей: {rows[i - 2][1] if i > 1 else rows[i - 1][1]!r} и {rows[i][1]!r}"
            )
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Автогенерация tools/make_i18n.py — не править вручную.\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        for i, (h, ru, en, es) in enumerate(rows):
            f.write(f"static const char i18n_{i:04d}_en[] PROGMEM = {cstr(en)};\n")
            f.write(f"static const char i18n_{i:04d}_es[] PROGMEM = {cstr(es)};\n")
        f.write("\nstruct I18nEntry { uint32_t h; const char* en; const char* es; };\n")
        f.write(f"constexpr int I18N_COUNT = {len(rows)};\n")
        f.write("static const I18nEntry I18N_TABLE[I18N_COUNT] PROGMEM = {\n")
        for i, (h, ru, en, es) in enumerate(rows):
            f.write(f"    {{0x{h:08X}u, i18n_{i:04d}_en, i18n_{i:04d}_es}}, // {ru}\n")
        f.write("};\n")
    print(f"make_i18n: {len(rows)} строк -> {os.path.relpath(OUT)}")


if __name__ == "__main__":
    main()
