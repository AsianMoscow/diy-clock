# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
#!/usr/bin/env python3
"""
Скачивает цитаты автора с socratify.net в файл формата quotes.txt для часов.

Запуск на ПК (Python 3, без дополнительных пакетов):
    python fetch_quotes.py https://socratify.net/quotes/igor-guberman "Игорь Губерман" quotes-guberman.txt

Файл предназначен для личного использования на роутере — в git его не добавлять.
"""
import html
import re
import sys
import time
import urllib.request

UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) diy-clock-quotes/1.0"
PAUSE = 1.0          # пауза между страницами, сек — не нагружаем сайт
MAX_PAGES = 100


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=20) as r:
        return r.read().decode(r.headers.get_content_charset() or "utf-8", "replace")


def clean(fragment):
    s = re.sub(r"(?i)<br\s*/?>", "\n", fragment)
    s = re.sub(r"(?i)</p\s*>\s*<p[^>]*>", "\n", s)
    s = re.sub(r"<[^>]+>", "", s)
    s = html.unescape(s).replace("\xa0", " ")
    lines = [re.sub(r"[ \t]+", " ", ln).strip() for ln in s.split("\n")]
    # убрать пустые строки внутри цитаты: в quotes.txt пустая строка = конец цитаты
    lines = [ln for ln in lines if ln]
    return "\n".join(lines)


def parse(page_html, slug):
    # каждая цитата — ссылка на /quotes/<автор>/<id>, текст цитаты внутри ссылки
    pat = re.compile(
        r'<a[^>]+href="(?:https?://socratify\.net)?/quotes/%s/(\d+)"[^>]*>(.*?)</a>' % re.escape(slug),
        re.S | re.I,
    )
    out = []
    for qid, body in pat.findall(page_html):
        text = clean(body)
        if len(text) >= 10:          # отсекаем служебные ссылки вроде «Читать»
            out.append((qid, text))
    return out


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    base, author, outfile = sys.argv[1].rstrip("/"), sys.argv[2], sys.argv[3]
    slug = base.split("/")[-1]

    seen, quotes = set(), []
    for n in range(1, MAX_PAGES + 1):
        url = base if n == 1 else f"{base}/page{n}"
        try:
            page = get(url)
        except Exception as e:
            print(f"страница {n}: {e} — останавливаюсь")
            break
        found = [(i, t) for i, t in parse(page, slug) if i not in seen]
        if not found:
            print(f"страница {n}: новых цитат нет — конец")
            break
        for i, t in found:
            seen.add(i)
            quotes.append(t)
        print(f"страница {n}: +{len(found)}, всего {len(quotes)}")
        time.sleep(PAUSE)

    # убрать повторы по тексту
    uniq, texts = [], set()
    for t in quotes:
        key = re.sub(r"\W+", "", t.lower())
        if key not in texts:
            texts.add(key)
            uniq.append(t)

    with open(outfile, "w", encoding="utf-8", newline="\n") as f:
        f.write(f"# Цитаты: {author}. Источник: {base}\n")
        f.write("# Личный файл для часов — не коммитить в git.\n\n")
        f.write(f"@author {author}\n\n")
        f.write("\n\n".join(uniq) + "\n")
    print(f"Готово: {len(uniq)} цитат -> {outfile}")


if __name__ == "__main__":
    main()