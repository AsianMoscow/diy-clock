#!/usr/bin/env python3
"""Факты дня для часов — офлайн, во флеш часов.

Скачивает из русской Википедии все 366 статей «13 октября» и т. п., чистит разметку так же, как
сервер (разделы «Памятные дни», «Этот день в истории», «Родились», «Народные приметы»), и
складывает в firmware/data/facts/MM.txt — по файлу на месяц:

    IDX 120,3480 3600,3392 ...     — на каждый день «смещение,длина» в байтах (31 пара)
    # Памятные дни                 — дальше дни подряд, в том же виде, что отдавал сервер
    ...

Запуск (нужен только Python 3, без пакетов; где открывается Википедия — ПК или хостинг):

    python firmware/tools/build_facts.py

Минут 3–5. Потом залить в часы:  cd firmware && pio run -e usb -t uploadfs
(по воздуху: pio run -e ota -t uploadfs). Прошивку отдельно перешивать не нужно.
"""
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "data", "facts")
WIKI_API = "https://ru.wikipedia.org/w/api.php"
WIKI_HEADERS = {"User-Agent": "DIYClock/1.0 (home clock; https://github.com/AsianMoscow/diy-clock)"}
MONTHS_GEN = ["января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа",
              "сентября", "октября", "ноября", "декабря"]
DAYS = [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31]
FACTS_LIMIT = 3800          # байт текста на день: часы держат день в буфере ~6 КБ, флеш — 2 МБ на всё
FS_SIZE = 2 * 1024 * 1024   # файловая система d1_mini (eagle.flash.4m2m.ld)

# шаблоны, которые на странице дают текст: берём первый (или нужный) параметр
_TPL_FIRST = {"нп", "нп1", "нп2", "нп3", "нп4", "нп5", "iw", "comment", "s", "nobr", "nowrap", "не переводить",
              "abbr", "ст", "с", "unicode", "sic", "w", "d", "anchor", "термин", "кавычки"}
_BOLD = "'" * 3
_ITAL = "'" * 2


def _tpl(m):
    parts = [p.strip() for p in m.group(1).split("|")]
    name = parts[0].lower()
    pos = [p for p in parts[1:] if "=" not in p]
    if name in ("lang", "langi", "iw2"):
        return pos[1] if len(pos) > 1 else ""
    if name.startswith("нп"):                  # {{нп|Статья|как показать|язык|оригинал}}
        return pos[1] if len(pos) > 1 and pos[1] else (pos[0] if pos else "")
    if name in _TPL_FIRST or name.startswith("lang-"):
        return pos[0] if pos else ""
    if name in ("--", "—", "-"):
        return "—"
    if name in ("°", "градус"):
        return "°"
    return ""                                  # флаги, сноски, оформление — выбросить


def wiki_clean(t):
    import html as _html
    t = re.sub(r"<!--.*?-->", "", t, flags=re.S)
    t = re.sub(r"<ref[^>/]*/>", "", t)
    t = re.sub(r"<ref[^>]*>.*?</ref>", "", t, flags=re.S)
    t = re.sub(r"<[^>]+>", "", t)
    for _ in range(8):                          # шаблоны бывают вложенными — снимаем изнутри
        t, n = re.subn(r"\{\{([^{}]*)\}\}", _tpl, t)
        if not n:
            break
    t = re.sub(r"\[\[(?:Файл|File|Изображение|Image|Категория|Category):[^\]]*\]\]", "", t, flags=re.I)
    t = re.sub(r"\[\[(?:[^|\]]*\|)?([^\]]*)\]\]", r"\1", t)
    t = re.sub(r"\[https?://\S+ ([^\]]*)\]", r"\1", t)
    t = re.sub(r"\[https?://[^\]]*\]", "", t)
    t = t.replace(_BOLD, "").replace(_ITAL, "")
    t = _html.unescape(t).replace("\xa0", " ")
    t = re.sub(r"\s+", " ", t).strip(" :;,")
    t = re.sub(r"\s+([,.;:])", r"\1", t)
    return t


# В шрифтах часов только ASCII, кириллица и пара десятков значков — остальное заменяем
_FONT_OK = set(range(0x20, 0x7F)) | {0x401, 0x451} | set(range(0x410, 0x450)) | {
    0xB0, 0xAB, 0xBB, 0xB7, 0x2013, 0x2014, 0x2026, 0x2116, 0x2212, 0x20BD, 0x20AC, 0xA5}
_FONT_MAP = {"‘": "'", "’": "'", "‚": "'", "“": "«", "”": "»", "„": "«", "‑": "-", "‐": "-",
             "−": "-", "×": "x", "½": "1/2", "¼": "1/4", "²": "2", "³": "3", "і": "i", "І": "I",
             "ї": "i", "Ї": "I", "є": "е", "Є": "Е", "ґ": "г", "Ґ": "Г", "ў": "у", "Ў": "У",
             "π": "пи", "ß": "ss", "æ": "ae", "Æ": "AE", "ø": "o", "Ø": "O",
             "œ": "oe", "ł": "l", "Ł": "L", "đ": "d", "ı": "i"}


def fit_font(t):
    import unicodedata
    out = []
    for ch in t:
        if ord(ch) in _FONT_OK:
            out.append(ch)
            continue
        ch = _FONT_MAP.get(ch, ch)
        if all(ord(c) in _FONT_OK for c in ch):
            out.append(ch)
            continue
        base = "".join(c for c in unicodedata.normalize("NFKD", ch) if ord(c) in _FONT_OK)
        if base and base != " ":
            out.append(base)                    # é → e, ü → u, ǎ → a
    t = "".join(out).replace("( ", "(").replace(" )", ")").replace("()", "")
    return re.sub(r"\s+", " ", t).strip()


def _short(t, n=240):
    if len(t) <= n:
        return t
    cut = t[:n].rsplit(" ", 1)[0].rstrip(",;:—- ")
    return cut + "…"


def wiki_sections(wikitext):
    """{'holidays': [...], 'events': [...], 'births': [...], 'omens': [...]} из вики-текста статьи о дне."""
    out = {"holidays": [], "events": [], "births": [], "omens": []}
    sec, year = None, None
    for raw in wikitext.splitlines():
        line = raw.strip()
        h = re.match(r"^(=+)\s*(.+?)\s*=+$", line)
        if h:
            if len(h.group(1)) == 2:
                name = h.group(2).lower()
                sec = ("holidays" if name.startswith("праздник") else
                       "events" if name.startswith("событи") else
                       "births" if name.startswith("родил") else
                       "omens" if ("примет" in name or name.startswith("народн")) else None)
            year = None
            continue
        if not sec or not line.startswith("*"):
            continue
        depth = len(line) - len(line.lstrip("*"))
        text = wiki_clean(line.lstrip("*: "))
        if not text or len(text) < 3:
            continue
        if sec in ("events", "births"):
            hdr = re.match(r"^(\d{1,4}(?: год)?(?: до н\. ?э\.)?)\s*:?$", text)
            if hdr:                                         # «* 1958:» — дальше пункты этого года
                year = re.sub(r" год$", "", hdr.group(1))
                continue
            lead = re.match(r"^(\d{1,4}(?: до н\. ?э\.)?)(?: год)?\s*[—–-]\s*(.+)$", text)
            if lead:
                year = lead.group(1)
                text = f"{lead.group(1)} — {lead.group(2)}"
            elif depth >= 2 and year:
                text = f"{year} — {text}"
        text = fit_font(text)
        if len(text) >= 3:
            out[sec].append(_short(text))
    return out


def _spread(items, n):
    """n пунктов, равномерно по списку — чтобы были разные века, а не только первые строки."""
    if len(items) <= n:
        return items
    step = len(items) / n
    return [items[int(i * step)] for i in range(n)]


def _year_key(item):
    """Год пункта «1961 — …» / «54 до н. э. — …»; пункты без года — в конец."""
    m = re.match(r"^(\d{1,4})( до н\. ?э\.)?\s+—", item)
    if not m:
        return -10 ** 6
    y = int(m.group(1))
    return -y if m.group(2) else y


def day_text(p):
    """Простой текст для часов: «# Раздел», дальше по пункту в строке. Парсить JSON на ESP8266 — дорого."""
    if p.get("err") and not p.get("sections"):
        return "!" + p["err"] + "\n"
    out = []
    for sec in p.get("sections", []):
        out.append("# " + sec["t"])
        out += [i.replace("\n", " ") for i in sec["items"]]
    return "\n".join(out) + "\n"


def day_payload_text(sec):
    """Как day_payload на сервере, но предел — по размеру готового текста."""
    plan = [("Памятные дни", "holidays", 6), ("Этот день в истории", "events", 16),
            ("Родились", "births", 6), ("Народные приметы", "omens", 3)]
    while True:
        sections = []
        for title, key, n in plan:
            if not sec[key]:
                continue
            items = _spread(sec[key], n)
            if key in ("events", "births"):
                items = sorted(items, key=_year_key, reverse=True)
            sections.append({"t": title, "items": items})
        text = day_text({"sections": sections})
        if len(text.encode()) <= FACTS_LIMIT or all(n <= 2 for _, _, n in plan):
            return text
        plan = [(t, k, max(2, n - (2 if k == "events" else 1))) for t, k, n in plan]


def fetch_wikitext(month, day):
    title = f"{day} {MONTHS_GEN[month - 1]}"
    q = urllib.parse.urlencode({"action": "parse", "page": title, "prop": "wikitext", "format": "json",
                                "formatversion": "2", "redirects": "1"})
    for attempt in range(4):
        try:
            req = urllib.request.Request(f"{WIKI_API}?{q}", headers=WIKI_HEADERS)
            with urllib.request.urlopen(req, timeout=30) as r:
                data = json.loads(r.read().decode("utf-8"))
            text = (data.get("parse") or {}).get("wikitext") or ""
            if text:
                return text
            raise RuntimeError("пустая статья")
        except Exception as e:
            if attempt == 3:
                raise
            print(f"   {title}: {e} — ещё раз", file=sys.stderr)
            time.sleep(3 * (attempt + 1))


def main():
    os.makedirs(OUT, exist_ok=True)
    total, failed = 0, []
    for m in range(1, 13):
        days = []
        for d in range(1, DAYS[m - 1] + 1):
            try:
                text = day_payload_text(wiki_sections(fetch_wikitext(m, d)))
            except Exception as e:
                print(f"!! {d} {MONTHS_GEN[m - 1]}: {e}", file=sys.stderr)
                failed.append(f"{d}.{m:02d}")
                text = ""
            days.append(text.encode("utf-8"))
            time.sleep(0.2)                        # бережно к Википедии
        # оглавление фиксированной ширины: смещения не зависят от его длины
        idx_len = len("IDX ") + 31 * len("0000000,00000 ") + 1
        off, pairs = idx_len, []
        for b in days:
            pairs.append((off if b else 0, len(b)))
            off += len(b)
        pairs += [(0, 0)] * (31 - len(pairs))
        idx = "IDX " + "".join(f"{o:07d},{n:05d} " for o, n in pairs)
        idx = idx[:idx_len - 1] + "\n"
        blob = idx.encode() + b"".join(days)
        path = os.path.join(OUT, f"{m:02d}.txt")
        with open(path, "wb") as f:
            f.write(blob)
        total += len(blob)
        print(f"{m:02d}.txt — {len(blob) // 1024} КБ")
    print(f"Всего {total // 1024} КБ из {FS_SIZE // 1024} КБ файловой системы часов")
    if failed:
        print("Не скачались: " + ", ".join(failed) + " — запустите скрипт ещё раз", file=sys.stderr)
        sys.exit(1)
    print("Готово. В часы: cd firmware && pio run -e usb -t uploadfs  (или -e ota)")


if __name__ == "__main__":
    main()
