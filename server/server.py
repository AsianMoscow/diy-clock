# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Бэкенд для DIY-часов: собирает данные в фоне и отдаёт их из кэша.

Эндпоинты:
  GET /api/v1/clock   — всё для часов, компактный JSON
  GET /api/v1/status  — версия сервера, состояние источников, какие часы подключались
  GET /api/balance    — старый формат для прежней прошивки
  GET /api/v1/quote   — одна цитата из quotes.txt: ?i=N (по номеру) или ?random=1
  POST /api/v1/sensors — часы присылают {"t": °C, "h": %, "p": гПа}
  GET /api/v1/history — история для графиков: ?hours=24&points=144&fields=t,p;
                        hours до 720 (месяц), points до 288; старые 24/144 и 24/48 прежние
  GET /api/v1/net     — Internet checker: проверка контрольных точек: ?force=1 — проверить сейчас
                        (+ аптайм и нагрузка роутера)
  POST /api/v1/reboot — перезагрузить роутер (заголовок X-Token = REBOOT_TOKEN)
  POST /api/v1/speed  — запустить тест скорости (GET — текущее состояние)
  POST /api/v1/ookla  — Speedtest by Ookla: пинг, джиттер, загрузка, отдача (GET — состояние)
  GET /api/v1/forecast — прогноз на сегодня и по часам на сутки (окно погоды на часах)
  GET /api/v1/day     — факты о дне из Википедии: ?m=10&d=13[&fmt=txt] (кэш в facts/)
"""
import os
import re
import json
import time
import random
import shutil
import hmac
import subprocess
import ipaddress
import asyncio
import logging
import sys

import aiohttp
from aiohttp import web

import binary_api

__version__ = "3.5.0"   # запасной вариант, если рядом нет firmware/VERSION (например, sparse checkout на роутере)


def file_version(default):
    """Версия из firmware/VERSION — того же файла, что и у прошивки: X.Y.Z.
    Суффикс по ветке: dev, feature/* и прочие — -dev, test — -test, fix — -fix;
    на main версия чистая: «3.6.1»."""
    here = os.path.dirname(os.path.abspath(__file__))
    try:
        with open(os.path.join(here, "..", "firmware", "VERSION"), encoding="utf-8") as f:
            base = f.read().strip()
    except OSError:
        return default
    if not re.match(r"^\d+\.\d+\.\d+$", base):
        return default
    branch = os.environ.get("CLOCK_BRANCH", "").strip()
    if not branch:
        try:
            r = subprocess.run(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=here,
                               capture_output=True, text=True, timeout=5)
            if r.returncode == 0:
                branch = r.stdout.strip()
        except Exception:
            pass
    if not branch or branch in ("main", "HEAD"):
        return base
    if branch in ("test", "fix"):
        return f"{base}-{branch}"
    return f"{base}-dev"


__version__ = file_version(__version__)

# ---------- Настройки (через переменные окружения, см. server.conf) ----------
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
# Каталог данных и кэшей (на RPi — /var/lib/diy-clock). Пути можно переопределить отдельно.
DATA_DIR = os.environ.get("DATA_DIR", BASE_DIR)


def ensure_data_dir():
    try:
        os.makedirs(DATA_DIR, exist_ok=True)
    except OSError as e:
        log.warning("каталог данных %s не создан: %s", DATA_DIR, e)


def required_env(name):
    value = os.environ.get(name)
    if not value:
        raise SystemExit(f"Не задана переменная окружения {name} (см. server.conf)")
    return value


BILL_URL = os.environ.get("BILL_URL", "https://bill.annex.pro/login/")
LOGIN = required_env("BILL_LOGIN")
PASSWORD = required_env("BILL_PASSWORD")

LATITUDE = float(os.environ.get("LAT", 45.0245))
LONGITUDE = float(os.environ.get("LON", 37.5022))
LOW_BALANCE = float(os.environ.get("LOW_BALANCE", 100))

HOST = os.environ.get("HOST", "0.0.0.0")   # на роутере — LAN-адрес
PORT = int(os.environ.get("PORT", 8080))
# Необязательный локальный SSH-туннель к сборщику на Raspberry Pi.
PI_SOURCE_URL = os.environ.get("PI_SOURCE_URL", "").rstrip("/")
if PI_SOURCE_URL:
    from urllib.parse import urlsplit
    relay_url = urlsplit(PI_SOURCE_URL)
    if (relay_url.scheme != "http" or relay_url.hostname not in ("127.0.0.1", "::1", "localhost")
            or relay_url.path or relay_url.query or relay_url.fragment or relay_url.username):
        raise SystemExit("PI_SOURCE_URL должен указывать на локальный HTTP-туннель")

# Интервалы обновления источников, сек
INTERVALS = {
    "balance": 3600,
    "weather": 900,
    "rates": 3 * 3600,
    "commodities": 900,
    "crypto": 300,
    "losses": 3600,
}
RETRY_AFTER_ERROR = 120

WEATHER_URL = (
    "https://api.open-meteo.com/v1/forecast"
    f"?latitude={LATITUDE}&longitude={LONGITUDE}"
    "&current=temperature_2m,weather_code,is_day,apparent_temperature,relative_humidity_2m,"
    "wind_speed_10m,wind_direction_10m,wind_gusts_10m,surface_pressure"
    "&hourly=temperature_2m,weather_code,precipitation_probability,is_day"
    "&daily=sunrise,sunset,temperature_2m_max,temperature_2m_min,precipitation_probability_max,"
    "precipitation_sum,uv_index_max,daylight_duration"
    "&wind_speed_unit=ms&forecast_days=2&timezone=auto"
)
CBR_URL = "https://www.cbr-xml-daily.ru/daily_json.js"
WAR_LOSSES_URL = "https://russianwarship.rip/api/v2/statistics/latest"

DEFAULT_HEADERS = {
    "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                  "(KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36",
    "Accept": "application/json, text/plain, */*",
}

logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
log = logging.getLogger("clock")


# ---------- Вспомогательное ----------
def pct_change(curr, prev):
    return round((curr - prev) / prev * 100, 2) if prev else 0.0


def parse_money(raw: str) -> float:
    raw = raw.replace("&nbsp;", " ").replace("\u2212", "-")
    m = re.search(r"-?\d[\d\s]*(?:[.,]\d+)?", raw)
    if not m:
        raise ValueError(f"cannot parse money: {raw!r}")
    return float(re.sub(r"\s", "", m.group(0)).replace(",", "."))


async def gather_dict(keys_to_coros: dict) -> dict:
    """Параллельные запросы; возвращает то, что получилось."""
    keys = list(keys_to_coros)
    results = await asyncio.gather(*keys_to_coros.values(), return_exceptions=True)
    out, errors = {}, []
    for k, r in zip(keys, results):
        if isinstance(r, Exception):
            errors.append(f"{k}: {r or type(r).__name__}")
        else:
            out[k] = r
    if errors:
        log.warning("partial errors: %s", "; ".join(errors))
    if not out:
        raise RuntimeError("all requests failed")
    return out


# ---------- Источники ----------
CSRF_RE = re.compile(r'name="csrfmiddlewaretoken"\s+value="([^"]+)"')
BALANCE_RE = re.compile(r'class="lk-balance__value lk-money">([^<]+)')


async def fetch_balance(_session):
    # Для биллинга — отдельная сессия: свежие куки на каждый вход
    timeout = aiohttp.ClientTimeout(total=25)
    headers = {**DEFAULT_HEADERS, "Referer": BILL_URL}
    async with aiohttp.ClientSession(headers=headers, timeout=timeout) as s:
        async with s.get(BILL_URL) as r:
            r.raise_for_status()
            html = await r.text()
        m = CSRF_RE.search(html)
        if not m:
            raise ValueError("CSRF token not found")
        payload = {"csrfmiddlewaretoken": m.group(1), "identifier": LOGIN, "password": PASSWORD}
        async with s.post(BILL_URL, data=payload) as r:
            r.raise_for_status()
            html = await r.text()

    m = BALANCE_RE.search(html)
    if not m:
        if "csrfmiddlewaretoken" in html:
            raise ValueError("login failed (login form returned)")
        raise ValueError("balance not found on page")
    return round(parse_money(m.group(1)), 2)


# Код погоды WMO -> (иконка, описание). Описания короткие: влезают в карточку часов (до ~124 px)
WMO = {
    0: ("sun", "ясно"), 1: ("sun", "малооблачно"), 2: ("cloud", "облачно"), 3: ("cloud", "пасмурно"),
    45: ("fog", "туман"), 48: ("fog", "изморозь"),
    51: ("rain", "морось"), 53: ("rain", "морось"), 55: ("rain", "морось"),
    56: ("rain", "гололёд"), 57: ("rain", "гололёд"),
    61: ("rain", "дождик"), 63: ("rain", "дождь"), 65: ("rain", "ливень"),
    66: ("rain", "гололёд"), 67: ("rain", "гололёд"),
    71: ("snow", "слабый снег"), 73: ("snow", "снег"), 75: ("snow", "снегопад"), 77: ("snow", "снег, крупа"),
    80: ("rain", "ливень"), 81: ("rain", "ливень"), 82: ("rain", "ливень"),
    85: ("snow", "снегопад"), 86: ("snow", "снегопад"),
    95: ("storm", "гроза"), 96: ("storm", "гроза, град"), 99: ("storm", "гроза, град"),
}


def _wmo_icon(code, is_day=1):
    icon, desc = WMO.get(int(code), ("cloud", "облачно"))
    if icon == "sun" and not is_day:
        icon = "moon"
    return icon, desc


WIND_DIRS = ["С", "СВ", "В", "ЮВ", "Ю", "ЮЗ", "З", "СЗ"]


def _hhmm(iso):                        # "2026-10-13T06:58" -> "06:58"
    return iso[11:16] if iso and len(iso) >= 16 else ""


def _r(v, nd=0):
    return None if v is None else (int(round(v)) if nd == 0 else round(v, nd))


async def fetch_weather(session):
    """Погода сейчас (для карточки), восход/закат и прогноз на сутки (для окна прогноза)."""
    async with session.get(WEATHER_URL) as r:
        r.raise_for_status()
        data = await r.json()

    cur = data["current"]
    code = int(cur["weather_code"])
    icon, desc = _wmo_icon(code, cur.get("is_day", 1))
    out = {"temp": int(round(cur["temperature_2m"])), "icon": icon, "desc": desc, "code": code}

    daily = data.get("daily") or {}
    if daily.get("sunrise"):
        out["rise"] = _hhmm(daily["sunrise"][0])
        out["set"] = _hhmm(daily["sunset"][0])
        out["daylen"] = int(daily.get("daylight_duration", [0])[0] or 0)        # секунды
        out["tmax"] = _r(daily.get("temperature_2m_max", [None])[0])
        out["tmin"] = _r(daily.get("temperature_2m_min", [None])[0])
        out["pop"] = _r(daily.get("precipitation_probability_max", [None])[0])
        out["psum"] = _r(daily.get("precipitation_sum", [None])[0], 1)
        out["uv"] = _r(daily.get("uv_index_max", [None])[0], 1)
    out["feels"] = _r(cur.get("apparent_temperature"))
    out["hum"] = _r(cur.get("relative_humidity_2m"))
    out["wind"] = _r(cur.get("wind_speed_10m"), 1)
    out["gust"] = _r(cur.get("wind_gusts_10m"), 1)
    wd = cur.get("wind_direction_10m")
    out["wdir"] = WIND_DIRS[int((wd + 22.5) // 45) % 8] if wd is not None else ""
    if cur.get("surface_pressure") is not None:
        out["press"] = int(round(cur["surface_pressure"] * 0.750062))          # мм рт. ст.

    # Прогноз по часам: ближайшие сутки, шаг 3 часа, начиная со следующего часа
    hourly = data.get("hourly") or {}
    times = hourly.get("time") or []
    now = (cur.get("time") or "")[:13]                 # "2026-10-13T08"
    start = next((i for i, t in enumerate(times) if t[:13] > now), 0)
    hours = []
    for i in range(start, min(start + 24, len(times)), 3):
        ic, _ = _wmo_icon(hourly["weather_code"][i], hourly.get("is_day", [1] * len(times))[i])
        hours.append({"h": _hhmm(times[i]), "t": _r(hourly["temperature_2m"][i]), "i": ic,
                      "p": _r((hourly.get("precipitation_probability") or [None] * len(times))[i])})
    out["hours"] = hours
    return out


CLOCK_WEATHER_KEYS = ("temp", "icon", "desc", "code", "rise", "set")


async def fetch_currency_rates(session):
    async with session.get(CBR_URL) as r:
        r.raise_for_status()
        data = json.loads(await r.text())   # ЦБ отдаёт application/javascript
    valute = data["Valute"]

    def unit(code):
        item = valute[code]
        return item["Value"] / item["Nominal"], item["Previous"] / item["Nominal"]

    rates = {}
    for code in ("USD", "EUR", "CNY"):
        if code in valute:
            c, p = unit(code)
            rates[code.lower()] = {"val": round(c, 2), "chg": round(c - p, 2), "pct": pct_change(c, p)}

    if all(k in valute for k in ("USD", "EUR", "CNY")):
        usd_c, usd_p = unit("USD")
        eur_c, eur_p = unit("EUR")
        cny_c, cny_p = unit("CNY")
        rates["eur_usd"] = {"val": round(eur_c / usd_c, 4), "pct": pct_change(eur_c / usd_c, eur_p / usd_p)}
        rates["usd_cny"] = {"val": round(usd_c / cny_c, 4), "pct": pct_change(usd_c / cny_c, usd_p / cny_p)}

    if not rates:
        raise ValueError("no rates in response")
    return rates


async def _yahoo(session, ticker):
    url = f"https://query1.finance.yahoo.com/v8/finance/chart/{ticker}?interval=1d&range=1d"
    async with session.get(url) as r:
        r.raise_for_status()
        data = await r.json()
    meta = data["chart"]["result"][0]["meta"]
    price = float(meta["regularMarketPrice"])
    prev = meta.get("chartPreviousClose") or meta.get("previousClose")
    return {"val": round(price, 2), "pct": pct_change(price, float(prev)) if prev else 0.0}


async def fetch_commodities(session):
    symbols = {"brent": "BZ=F", "wti": "CL=F", "gas": "NG=F", "heating": "HO=F"}
    return await gather_dict({k: _yahoo(session, t) for k, t in symbols.items()})


async def _binance(session, symbol):
    url = f"https://api.binance.com/api/v3/ticker/24hr?symbol={symbol}"
    async with session.get(url) as r:
        r.raise_for_status()
        item = await r.json()
    price = float(item["lastPrice"])
    return {"val": round(price, 2 if price < 1000 else 1), "pct": round(float(item["priceChangePercent"]), 2)}


async def fetch_crypto(session):
    pairs = {"btc": "BTCUSDT", "eth": "ETHUSDT", "sol": "SOLUSDT", "ton": "TONUSDT"}
    return await gather_dict({k: _binance(session, s) for k, s in pairs.items()})


async def fetch_losses(session):
    async with session.get(WAR_LOSSES_URL) as r:
        r.raise_for_status()
        raw = await r.json(content_type=None)
    data = raw["data"]
    stats, inc = data.get("stats", {}), data.get("increase", {})

    def pair(key):
        return {"total": stats.get(key, 0), "inc": inc.get(key, 0)}

    return {
        "day": data.get("day", 0),
        "personnel": pair("personnel_units"),
        "tanks": pair("tanks"),
        "apv": pair("armoured_fighting_vehicles"),
        "artillery": pair("artillery_systems"),
        "uav": pair("uav_systems"),
    }


# ---------- Кэш и фоновые обновления ----------
class Source:
    def __init__(self, name, fetch, merge=False):
        self.name = name
        self.fetch = fetch
        self.merge = merge          # частичный успех не стирает старые значения
        self.interval = INTERVALS[name]
        self.data = None
        self.updated = None
        self.error = None

    def age(self):
        return int(time.time() - self.updated) if self.updated else None


SOURCES = {
    "balance": Source("balance", fetch_balance),
    "weather": Source("weather", fetch_weather),
    "rates": Source("rates", fetch_currency_rates),
    "commodities": Source("commodities", fetch_commodities, merge=True),
    "crypto": Source("crypto", fetch_crypto, merge=True),
    "losses": Source("losses", fetch_losses),
}


# Последние удачные данные всех источников — на диск: после перезапуска сервера или роутера
# часы сразу получают их (с честным возрастом), а не пустоту до первого удачного запроса.
SOURCES_CACHE = os.environ.get("SOURCES_CACHE", os.path.join(DATA_DIR, "sources_cache.json"))


def save_sources():
    snap = {n: {"data": s.data, "updated": s.updated} for n, s in SOURCES.items() if s.data is not None}
    try:
        ensure_data_dir()
        os.makedirs(os.path.dirname(os.path.abspath(SOURCES_CACHE)), exist_ok=True)
        tmp = SOURCES_CACHE + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(snap, f, ensure_ascii=False)
        os.replace(tmp, SOURCES_CACHE)
    except OSError as e:
        log.warning("кэш источников не записан: %s", e)


def load_sources():
    try:
        with open(SOURCES_CACHE, encoding="utf-8") as f:
            snap = json.load(f)
    except (OSError, ValueError):
        return
    for name, v in snap.items():
        src = SOURCES.get(name)
        if src and src.data is None and v.get("data") is not None:
            src.data, src.updated = v["data"], v.get("updated")
    log.info("кэш источников: %s", ", ".join(snap))


async def run_source(src: Source, session):
    while True:
        try:
            if PI_SOURCE_URL and src.name in ("weather", "losses"):
                async with session.get(f"{PI_SOURCE_URL}/{src.name}") as response:
                    response.raise_for_status()
                    result = await response.json()
                if not isinstance(result, dict) or not result:
                    raise ValueError("сборщик вернул пустые или неверные данные")
            else:
                result = await src.fetch(session)
            if src.merge and isinstance(src.data, dict):
                result = {**src.data, **result}
            src.data, src.updated, src.error = result, time.time(), None
            log.info("[%s] ok", src.name)
            save_sources()
            delay = src.interval
        except asyncio.CancelledError:
            raise
        except Exception as e:
            src.error = str(e) or type(e).__name__
            log.warning("[%s] error: %s", src.name, src.error)
            delay = RETRY_AFTER_ERROR
        await asyncio.sleep(delay)


def section(name, transform=None):
    """{"ok": последняя попытка удалась, "age": сек с обновления, "data": ...}"""
    src = SOURCES[name]
    data = src.data
    if transform is not None and data is not None:
        data = transform(data)
    return {"ok": src.error is None and src.data is not None, "age": src.age(), "data": data}


# ---------- Internet checker ----------
# Роутер раз в NET_INTERVAL секунд проверяет контрольные точки, часы показывают итог шариком
# в углу главного экрана, а касание шарика открывает список точек.
# NET_CHECKS в server.conf — свои точки, по одной на строку (или через «;»):
#   Название|ping|хост             ping (на роутере)
#   Название|dns|домен             резолвится ли имя
#   Название|http|https://адрес    HTTP-ответ 2xx/3xx (и 4xx — сайт ответил)
#   ...|хост@awg3pl                через интерфейс туннеля (для http нужен curl)
# Точки на частных адресах (шлюз и т.п.) не считаются «интернетом»: если отвечают только они —
# итог «нет интернета».
DEFAULT_NET_CHECKS = """
Шлюз Keenetic|ping|192.168.10.1
Интернет (Яндекс DNS)|ping|77.88.8.8
DNS|dns|ya.ru
Яндекс|http|https://ya.ru
Google|http|https://www.google.com/generate_204
Туннель AWG|ping|1.1.1.1@awg3pl
YouTube через туннель|http|https://www.youtube.com@awg3pl
Instagram через туннель|http|https://www.instagram.com@awg3pl
"""
NET_INTERVAL = int(os.environ.get("NET_INTERVAL", 120))
REBOOT_TOKEN = os.environ.get("REBOOT_TOKEN", "")      # пусто — перезагрузка с часов выключена
REBOOT_CMD = os.environ.get("REBOOT_CMD", "reboot")
NET_MAX_CHECKS = 8          # больше на экран часов не поместится
NET_DOH = "https://1.1.1.1/dns-query"


def parse_net_checks(text):
    checks = []
    for raw in re.split(r"[;\n]", text or ""):
        raw = raw.strip()
        if not raw or raw.startswith("#"):
            continue
        parts = [p.strip() for p in raw.split("|")]
        if len(parts) != 3 or parts[1] not in ("ping", "dns", "http"):
            log.warning("NET_CHECKS: не понял строку %r", raw)
            continue
        name, kind, target = parts
        iface = None
        m = re.match(r"^(.+)@([A-Za-z][\w.-]*)$", target)   # «адрес@интерфейс»
        if m:
            target, iface = m.group(1), m.group(2)
        checks.append({"name": name[:30], "kind": kind, "target": target, "iface": iface})
    return checks[:NET_MAX_CHECKS]


NET_CHECKS = parse_net_checks(os.environ.get("NET_CHECKS") or DEFAULT_NET_CHECKS)


def is_local_target(chk):
    host = chk["target"]
    if chk["kind"] == "http":
        host = re.sub(r"^https?://", "", host).split("/")[0].split(":")[0]
    try:
        return ipaddress.ip_address(host).is_private
    except ValueError:
        return False


async def run_cmd(args, timeout):
    proc = await asyncio.create_subprocess_exec(
        *args, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL)
    try:
        out, _ = await asyncio.wait_for(proc.communicate(), timeout)
    except asyncio.TimeoutError:
        proc.kill()
        await proc.wait()
        return None, ""
    return proc.returncode, out.decode("utf-8", "replace")


async def check_ping(chk):
    if not shutil.which("ping"):
        return False, None, "нет ping"
    args = ["ping", "-c", "1", "-W", "2"]
    if chk["iface"]:
        args += ["-I", chk["iface"]]
    t0 = time.monotonic()
    rc, out = await run_cmd(args + [chk["target"]], 5)
    if rc != 0:
        return False, None, "нет ответа"
    m = re.search(r"time[=<]([\d.]+)", out)
    return True, round(float(m.group(1))) if m else round((time.monotonic() - t0) * 1000), ""


async def check_dns(chk):
    loop = asyncio.get_running_loop()
    t0 = time.monotonic()
    try:
        await asyncio.wait_for(loop.getaddrinfo(chk["target"], 443), 5)
    except Exception:
        return False, None, "не резолвится"
    return True, round((time.monotonic() - t0) * 1000), ""


async def check_http(chk, session):
    t0 = time.monotonic()
    if not chk["iface"]:
        try:
            async with session.get(chk["target"], allow_redirects=False,
                                   timeout=aiohttp.ClientTimeout(total=8)) as r:
                code = r.status
        except asyncio.TimeoutError:
            return False, None, "таймаут"
        except Exception:
            return False, None, "нет соединения"
        ms = round((time.monotonic() - t0) * 1000)
        return (code < 500), ms, "" if code < 500 else f"HTTP {code}"

    # Через туннель: DNS роутера может отдавать fake-IP podkop или подмену провайдера,
    # поэтому имя резолвим по DoH через сам туннель, а потом стучимся по этому адресу.
    host = re.sub(r"^https?://", "", chk["target"]).split("/")[0]
    if not shutil.which("curl"):
        return False, None, "нет curl"
    rc, out = await run_cmd(["curl", "-s", "-m", "5", "--interface", chk["iface"],
                             "-H", "accept: application/dns-json",
                             f"{NET_DOH}?name={host}&type=A"], 7)
    m = re.search(r'"data"\s*:\s*"(\d+\.\d+\.\d+\.\d+)"', out or "")
    if rc != 0 or not m:
        return False, None, "туннель: нет DNS"
    t0 = time.monotonic()
    rc, out = await run_cmd(["curl", "-s", "-o", "/dev/null", "-m", "8", "--interface", chk["iface"],
                             "--resolve", f"{host}:443:{m.group(1)}",
                             "-w", "%{http_code}", chk["target"]], 10)
    ms = round((time.monotonic() - t0) * 1000)
    code = int(out) if (out or "").isdigit() else 0
    if code == 0:
        return False, None, "таймаут" if rc == 28 else "нет соединения"
    return (code < 500), ms, "" if code < 500 else f"HTTP {code}"


class NetState:
    results = []        # [{"name", "ok", "ms", "err", "local"}]
    updated = 0.0
    running = None      # asyncio.Task текущей проверки


async def net_check_once(session):
    async def one(chk):
        try:
            if chk["kind"] == "ping":
                ok, ms, err = await check_ping(chk)
            elif chk["kind"] == "dns":
                ok, ms, err = await check_dns(chk)
            else:
                ok, ms, err = await check_http(chk, session)
        except Exception as e:
            ok, ms, err = False, None, (str(e) or type(e).__name__)[:24]
        return {"name": chk["name"], "ok": ok, "ms": ms, "err": err, "local": is_local_target(chk)}

    NetState.results = await asyncio.gather(*(one(c) for c in NET_CHECKS))
    NetState.updated = time.time()
    bad = [r["name"] for r in NetState.results if not r["ok"]]
    if bad:
        log.info("[net] не отвечают: %s", ", ".join(bad))


async def net_refresh(session):
    """Одна проверка за раз: параллельные запросы ждут уже идущую."""
    if NetState.running is None or NetState.running.done():
        NetState.running = asyncio.create_task(net_check_once(session))
    await asyncio.shield(NetState.running)


async def net_loop(session):
    while True:
        try:
            await net_refresh(session)
        except asyncio.CancelledError:
            raise
        except Exception as e:
            log.warning("[net] error: %s", e)
        await asyncio.sleep(NET_INTERVAL)


# ---------- Тест скорости ----------
# Роутер качает файл (по умолчанию 100 МБ с speedtest.selectel.ru) и считает скорость;
# часы раз в ~0,4 с спрашивают текущее значение и двигают стрелку.
SPEED_URL = os.environ.get("SPEED_URL", "https://speedtest.selectel.ru/100MB")
SPEED_MAX_SEC = float(os.environ.get("SPEED_MAX_SEC", 15))   # дольше не качаем, даже если файл не кончился
SPEED_WINDOW = 1.0                                          # текущая скорость — за последнюю секунду


class Speed:
    running = False
    task = None
    t0 = 0.0
    elapsed = 0.0
    bytes = 0
    cur = 0.0           # Мбит/с за последнюю секунду
    avg = 0.0           # Мбит/с за весь тест
    err = ""
    done = False
    finished_at = 0.0


async def speed_run(session):
    Speed.running, Speed.done, Speed.err = True, False, ""
    Speed.bytes, Speed.cur, Speed.avg, Speed.elapsed = 0, 0.0, 0.0, 0.0
    Speed.t0 = time.monotonic()
    window = []                                   # (время, байт всего)
    try:
        timeout = aiohttp.ClientTimeout(total=SPEED_MAX_SEC + 20, sock_connect=10, sock_read=10)
        async with session.get(SPEED_URL, timeout=timeout) as r:
            if r.status != 200:
                raise RuntimeError(f"HTTP {r.status}")
            t_start = time.monotonic()            # считаем от первого байта ответа, без рукопожатия
            window.append((t_start, 0))
            async for chunk in r.content.iter_chunked(64 * 1024):
                now = time.monotonic()
                Speed.bytes += len(chunk)
                window.append((now, Speed.bytes))
                while len(window) > 2 and now - window[1][0] >= SPEED_WINDOW:
                    window.pop(0)
                dt = now - window[0][0]
                if dt > 0.05:
                    Speed.cur = (Speed.bytes - window[0][1]) * 8 / dt / 1e6
                Speed.elapsed = now - t_start
                if Speed.elapsed > 0:
                    Speed.avg = Speed.bytes * 8 / Speed.elapsed / 1e6
                if Speed.elapsed >= SPEED_MAX_SEC:
                    break
    except asyncio.CancelledError:
        raise
    except asyncio.TimeoutError:
        Speed.err = "таймаут"
    except Exception as e:
        Speed.err = (str(e) or type(e).__name__)[:60]
    finally:
        Speed.running, Speed.done = False, True
        Speed.finished_at = time.time()
        log.info("[speed] %.1f Мбит/с, %.1f МБ за %.1f с%s", Speed.avg, Speed.bytes / 1e6,
                 Speed.elapsed, f", ошибка: {Speed.err}" if Speed.err else "")


def speed_state():
    return {"running": Speed.running, "done": Speed.done, "cur": round(Speed.cur, 1),
            "avg": round(Speed.avg, 1), "mb": round(Speed.bytes / 1e6, 1),
            "sec": round(Speed.elapsed, 1), "err": Speed.err}


# ---------- Speedtest by Ookla (вкладка «Speedtest» на часах) ----------
# Официальный консольный speedtest: пинг, джиттер, загрузка, отдача, потери, сервер, провайдер.
# Ставится на роутер отдельно (см. README). Прогресс читаем построчно: -f jsonl -p yes.
OOKLA_BIN = os.environ.get("OOKLA_BIN") or shutil.which("speedtest") or "/usr/bin/speedtest"
OOKLA_SERVER = os.environ.get("OOKLA_SERVER", "")           # id сервера; пусто — выберет сам
OOKLA_TIMEOUT = 120


class Ookla:
    running = False
    done = False
    phase = ""          # start / ping / download / upload / done
    progress = 0.0      # 0..1 текущей фазы
    ping = None
    jitter = None
    dl = None           # Мбит/с
    ul = None
    loss = None         # %
    server = ""
    isp = ""
    url = ""
    err = ""
    task = None


def _mbps(bw):
    return round(bw * 8 / 1e6, 1) if isinstance(bw, (int, float)) else None


def ookla_line(ev):
    t = ev.get("type")
    if t == "testStart":
        srv = ev.get("server") or {}
        Ookla.server = ", ".join(x for x in (srv.get("name"), srv.get("location")) if x)[:60]
        Ookla.isp = (ev.get("isp") or "")[:40]
        Ookla.phase = "start"
    elif t == "ping":
        p = ev.get("ping") or {}
        Ookla.phase, Ookla.progress = "ping", p.get("progress", 0) or 0
        Ookla.ping, Ookla.jitter = p.get("latency"), p.get("jitter")
    elif t in ("download", "upload"):
        d = ev.get(t) or {}
        Ookla.phase, Ookla.progress = t, d.get("progress", 0) or 0
        if t == "download":
            Ookla.dl = _mbps(d.get("bandwidth"))
        else:
            Ookla.ul = _mbps(d.get("bandwidth"))
    elif t == "result":
        p = ev.get("ping") or {}
        Ookla.ping, Ookla.jitter = p.get("latency", Ookla.ping), p.get("jitter", Ookla.jitter)
        Ookla.dl = _mbps((ev.get("download") or {}).get("bandwidth")) or Ookla.dl
        Ookla.ul = _mbps((ev.get("upload") or {}).get("bandwidth")) or Ookla.ul
        Ookla.loss = ev.get("packetLoss")
        Ookla.url = ((ev.get("result") or {}).get("url") or "")[:80]
        Ookla.phase, Ookla.progress = "done", 1.0
    elif t == "log" and ev.get("level") == "error":
        Ookla.err = (ev.get("message") or "ошибка")[:60]


async def ookla_run():
    Ookla.running, Ookla.done, Ookla.err = True, False, ""
    Ookla.phase, Ookla.progress = "start", 0.0
    Ookla.ping = Ookla.jitter = Ookla.dl = Ookla.ul = Ookla.loss = None
    Ookla.server = Ookla.isp = Ookla.url = ""
    if not os.path.exists(OOKLA_BIN):
        Ookla.err = "Нет speedtest на роутере"
        Ookla.running, Ookla.done = False, True
        return
    args = [OOKLA_BIN, "--accept-license", "--accept-gdpr", "-f", "jsonl", "-p", "yes"]
    if OOKLA_SERVER:
        args += ["-s", OOKLA_SERVER]
    env = {**os.environ, "HOME": os.environ.get("HOME") or "/root"}   # туда speedtest пишет согласие с лицензией
    proc = None
    try:
        proc = await asyncio.create_subprocess_exec(*args, stdout=asyncio.subprocess.PIPE,
                                                    stderr=asyncio.subprocess.PIPE, env=env)

        async def read():
            async for raw in proc.stdout:
                line = raw.decode("utf-8", "replace").strip()
                if line.startswith("{"):
                    try:
                        ookla_line(json.loads(line))
                    except ValueError:
                        pass
            await proc.wait()

        await asyncio.wait_for(read(), OOKLA_TIMEOUT)
        if proc.returncode and not Ookla.err:
            tail = (await proc.stderr.read()).decode("utf-8", "replace").strip().splitlines()
            Ookla.err = (tail[-1] if tail else f"код {proc.returncode}")[:60]
    except asyncio.TimeoutError:
        Ookla.err = "таймаут"
    except asyncio.CancelledError:
        raise
    except Exception as e:
        Ookla.err = (str(e) or type(e).__name__)[:60]
    finally:
        if proc and proc.returncode is None:
            proc.kill()
        Ookla.running, Ookla.done = False, True
        log.info("[ookla] пинг %s мс, джиттер %s, ↓%s ↑%s Мбит/с, потери %s%s", Ookla.ping, Ookla.jitter,
                 Ookla.dl, Ookla.ul, Ookla.loss, f", ошибка: {Ookla.err}" if Ookla.err else "")


def _r(x, n=1):
    return round(x, n) if isinstance(x, (int, float)) else None


def ookla_state():
    return {"running": Ookla.running, "done": Ookla.done, "phase": Ookla.phase,
            "progress": _r(Ookla.progress, 2) or 0, "ping": _r(Ookla.ping), "jitter": _r(Ookla.jitter),
            "dl": Ookla.dl, "ul": Ookla.ul, "loss": _r(Ookla.loss), "server": Ookla.server,
            "isp": Ookla.isp, "url": Ookla.url, "err": Ookla.err}


def net_summary():
    res = NetState.results
    if not NetState.updated:
        return {"state": "unknown", "ok": 0, "total": len(NET_CHECKS), "age": None}
    ok = sum(r["ok"] for r in res)
    inet_ok = any(r["ok"] and not r["local"] for r in res)
    state = "down" if not inet_ok else ("ok" if ok == len(res) else "partial")
    return {"state": state, "ok": ok, "total": len(res), "age": int(time.time() - NetState.updated)}


# ---------- Цитаты ----------
# Файл quotes.txt в DATA_DIR (или путь в QUOTES_FILE). Формат:
#   # комментарий
#   @author Имя Автора        — автор для следующих цитат (можно менять по ходу файла)
#   текст цитаты, можно в несколько строк (стихи)
#   <пустая строка>           — разделитель цитат
#   — Другой автор            — строка с тире в конце цитаты задаёт автора только ей
# Файл перечитывается автоматически, если изменился.
QUOTES_FILE = os.environ.get("QUOTES_FILE", os.path.join(DATA_DIR, "quotes.txt"))
QUOTE_MAX = 900                       # байт текста одной цитаты — с запасом для часов
_quotes = {"mtime": None, "items": []}

# Символы, которых нет в шрифте часов, — заменяем на близкие
_QUOTE_FIX = str.maketrans({"’": "'", "‘": "'",
                            "\u00a0": " ", "\u202f": " ", "\u2009": " ", "‑": "-", "−": "-"})


_QUOTE_MARKS = "“”„‟\""


def fix_quotes(text):
    """Любые кавычки -> «ёлочки». Направление — по месту, а не по символу: на сайтах
    встречаются „…“, “…” и "…", и один и тот же символ бывает то открывающим, то закрывающим."""
    out = []
    for i, ch in enumerate(text):
        if ch in _QUOTE_MARKS:
            prev = text[i - 1] if i else " "
            out.append("«" if prev.isspace() or prev in "([{«—–-/" else "»")
        else:
            out.append(ch)
    return "".join(out)


def load_quotes():
    try:
        mtime = os.path.getmtime(QUOTES_FILE)
    except OSError:
        _quotes.update(mtime=None, items=[])
        return _quotes["items"]
    if mtime == _quotes["mtime"]:
        return _quotes["items"]

    items, author, block = [], "", []

    def flush():
        lines = [ln.rstrip() for ln in block]
        while lines and not lines[-1]:
            lines.pop()
        if not lines:
            return
        own = author
        if lines[-1].lstrip().startswith(("— ", "-- ", "– ")):
            own = lines.pop().lstrip("—–- ").strip()
        text = fix_quotes("\n".join(lines).translate(_QUOTE_FIX)).strip()
        if text:
            items.append({"text": text.encode()[:QUOTE_MAX].decode(errors="ignore"), "author": own})

    with open(QUOTES_FILE, encoding="utf-8") as f:
        for raw in f:
            line = raw.rstrip("\n")
            if line.startswith("#"):
                continue
            if line.startswith("@author"):
                flush()
                block = []
                author = line[len("@author"):].strip()
                continue
            if not line.strip():
                flush()
                block = []
            else:
                block.append(line)
    flush()
    _quotes.update(mtime=mtime, items=items)
    log.info("цитаты: загружено %d из %s", len(items), QUOTES_FILE)
    return items



# ---------- Факты о дне (полноэкранная карточка даты в календаре) ----------
# Роутер берёт статью «13 октября» из русской Википедии (разделы «Праздники и памятные дни»,
# «События», «Родились», «Приметы»), чистит вики-разметку, отбирает самое интересное и
# кэширует на диск: facts/MM-DD.json рядом с server.py. Часы спрашивают /api/v1/day?m=10&d=13.
FACTS_DIR = os.environ.get("FACTS_DIR", os.path.join(DATA_DIR, "facts"))
WEEK_FILE = os.environ.get("WEEK_FILE", os.path.join(DATA_DIR, "week.json"))
FACTS_MAX_AGE = 60 * 86400                 # раз в два месяца освежать кэш
FACTS_VER = 2                              # меняется формат/порядок — старый кэш пересобирается
FACTS_LIMIT = 4600                         # байт текста на день — столько часы держат в памяти
WIKI_API = "https://ru.wikipedia.org/w/api.php"
MONTHS_GEN = ["января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа",
              "сентября", "октября", "ноября", "декабря"]
WIKI_HEADERS = {"User-Agent": "DIYClock/1.0 (home clock; https://github.com/AsianMoscow/diy-clock)"}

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


def day_payload(sec):
    plan = [("Памятные дни", "holidays", 6), ("Этот день в истории", "events", 16),
            ("Родились", "births", 6), ("Народные приметы", "omens", 3)]
    while True:
        sections = []
        for title, key, n in plan:
            if not sec[key]:
                continue
            items = _spread(sec[key], n)
            if key in ("events", "births"):            # сверху новее, дальше вглубь веков
                items = sorted(items, key=_year_key, reverse=True)
            sections.append({"t": title, "items": items})
        size = len(json.dumps(sections, ensure_ascii=False).encode())
        if size <= FACTS_LIMIT or all(n <= 2 for _, _, n in plan):
            return sections
        plan = [(t, k, max(2, n - (2 if k == "events" else 1))) for t, k, n in plan]   # не влезло — меньше


async def fetch_day(session, month, day):
    title = f"{day} {MONTHS_GEN[month - 1]}"
    params = {"action": "parse", "page": title, "prop": "wikitext", "format": "json",
              "formatversion": "2", "redirects": "1"}
    async with session.get(WIKI_API, params=params, headers=WIKI_HEADERS,
                           timeout=aiohttp.ClientTimeout(total=15)) as r:
        r.raise_for_status()
        data = await r.json(content_type=None)
    wikitext = (data.get("parse") or {}).get("wikitext") or ""
    if not wikitext:
        raise RuntimeError("пустая статья")
    return {"v": FACTS_VER, "title": title, "src": "Википедия", "sections": day_payload(wiki_sections(wikitext))}


def day_text(p):
    """Простой текст фактов дня; для старых часов и бинарного BLOB_CHUNK."""
    return binary_api.day_text(p)


def week_rows():
    """Семь дней недельной сводки из week.json (до переноса службы недели в API RPi)."""
    cache = {}
    try:
        with open(WEEK_FILE, encoding="utf-8") as f:
            data = json.load(f)
        if isinstance(data, dict):
            cache = {k: v for k, v in data.items() if isinstance(v, dict)}
    except FileNotFoundError:
        pass
    except Exception as e:
        log.warning("неделя: не удалось прочитать %s: %s", WEEK_FILE, e)
    from week import dates, rows
    return rows(dates(), cache)


async def day_get(session, month, day):
    """Кэш или свежие факты дня; без кэша ошибка источника пробрасывается вызывающему."""
    os.makedirs(FACTS_DIR, exist_ok=True)
    path = os.path.join(FACTS_DIR, f"{month:02d}-{day:02d}.json")
    cached = None
    if os.path.exists(path):
        try:
            with open(path, encoding="utf-8") as f:
                cached = json.load(f)
        except (OSError, ValueError):
            cached = None
    if cached and cached.get("v") == FACTS_VER and time.time() - os.path.getmtime(path) < FACTS_MAX_AGE:
        return cached
    try:
        fresh = await fetch_day(session, month, day)
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(fresh, f, ensure_ascii=False)
        os.replace(tmp, path)
        return fresh
    except Exception as e:
        log.warning("[day] %02d-%02d: %s", month, day, e)
        if cached:                                   # старый кэш лучше, чем ничего
            return cached
        raise


async def day_handler(request):
    note_client(request)
    txt = request.query.get("fmt") == "txt"

    def reply(p):
        if txt:
            return web.Response(text=day_text(p), content_type="text/plain", charset="utf-8")
        return web.json_response(p)

    try:
        m, d = int(request.query.get("m", 0)), int(request.query.get("d", 0))
        if not (1 <= m <= 12 and 1 <= d <= 31):
            raise ValueError
    except ValueError:
        return web.json_response({"err": "нужны m и d"}, status=400)
    try:
        p = await day_get(request.app["session"], m, d)
    except Exception:
        p = {"err": "Нет связи с Википедией", "sections": []}
    return reply(p)


async def forecast_handler(request):
    """Окно прогноза на часах: всё о погоде на сегодня и по часам на сутки вперёд."""
    note_client(request)
    return web.json_response(section("weather"))


async def quote_handler(request):
    items = load_quotes()
    if not items:
        return web.json_response({"count": 0, "i": 0, "text": "", "author": ""})
    if request.query.get("random"):
        i = random.randrange(len(items))
    else:
        try:
            i = int(request.query.get("i", "0")) % len(items)
        except ValueError:
            i = 0
    q = items[i]
    return web.json_response({"count": len(items), "i": i, "text": q["text"], "author": q["author"]})


# ---------- История датчиков (графики) ----------
# Минутные показания часов: {минута_unix: {"t": °C, "h": %, "p": гПа}}. Храним 35 суток,
# раз в 10 минут и при остановке сохраняем в файл (не в /tmp — там оперативная память).
# Формат v2: {"version": 2, "samples": {...}}. Старый плоский словарь минут читается и
# переписывается в v2 при загрузке.
HISTORY_FILE = os.environ.get("HISTORY_FILE", os.path.join(DATA_DIR, "history.json"))
HISTORY_VERSION = 2
HISTORY_KEEP_MIN = 35 * 24 * 60
HISTORY_SAVE_SEC = 600
SENSORS = {}


def _num(v, lo, hi):
    try:
        v = float(v)
    except (TypeError, ValueError):
        return None
    return v if lo <= v <= hi else None


def _sensor_record(data):
    if not isinstance(data, dict):
        return {}
    return {k: x for k, x in (("t", _num(data.get("t"), -40, 80)),
                              ("h", _num(data.get("h"), 0, 100)),
                              ("p", _num(data.get("p"), 300, 1200))) if x is not None}


def history_parse(raw):
    """Разбирает v2 и старый формат; возвращает (минуты, признак_старого_формата)."""
    if not isinstance(raw, dict):
        raise ValueError("ожидался объект")
    if "version" in raw or "samples" in raw:
        if raw.get("version") != HISTORY_VERSION or not isinstance(raw.get("samples"), dict):
            raise ValueError("неизвестный формат истории")
        samples, legacy = raw["samples"], False
    else:
        samples, legacy = raw, True
    out = {}
    for k, v in samples.items():
        try:
            minute = int(k)
        except (TypeError, ValueError):
            continue
        rec = _sensor_record(v)
        if rec:
            out[minute] = rec
    return out, legacy


def history_load():
    try:
        with open(HISTORY_FILE, encoding="utf-8") as f:
            samples, legacy = history_parse(json.load(f))
    except FileNotFoundError:
        return
    except Exception as e:
        log.warning("история: не удалось прочитать %s: %s", HISTORY_FILE, e)
        return
    SENSORS.clear()
    SENSORS.update(samples)
    history_prune()
    log.info("история: загружено %d минут из %s", len(SENSORS), HISTORY_FILE)
    if legacy:
        log.info("история: старый формат перенесён в v%d", HISTORY_VERSION)
        history_save()


def history_save():
    tmp = HISTORY_FILE + ".tmp"
    try:
        ensure_data_dir()
        os.makedirs(os.path.dirname(os.path.abspath(HISTORY_FILE)), exist_ok=True)
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({"version": HISTORY_VERSION, "samples": SENSORS}, f, separators=(",", ":"))
        os.replace(tmp, HISTORY_FILE)   # атомарно: файл не испортится при сбое питания
    except Exception as e:
        log.warning("история: не удалось сохранить: %s", e)


def history_prune():
    edge = int(time.time() // 60) - HISTORY_KEEP_MIN
    for k in [k for k in SENSORS if k < edge]:
        del SENSORS[k]


async def history_saver():
    while True:
        await asyncio.sleep(HISTORY_SAVE_SEC)
        history_prune()
        history_save()


async def sensors_handler(request):
    note_client(request)
    try:
        data = await request.json()
    except Exception:
        return web.json_response({"ok": False, "error": "bad json"}, status=400)
    rec = _sensor_record(data)
    if not rec:
        return web.json_response({"ok": False, "error": "no values"}, status=400)
    SENSORS[int(time.time() // 60)] = rec
    return web.json_response({"ok": True})


def history_series(start, step, points, fields):
    """Средние по интервалам в step минут. Пропуски минут допустимы: точка считается
    по имеющимся значениям, а интервал без единого измерения даёт None (разрыв графика)."""
    out = {f: [] for f in fields}
    for i in range(points):
        sums = {f: [0.0, 0] for f in fields}
        for m in range(start + i * step, start + (i + 1) * step):
            rec = SENSORS.get(m)
            if not rec:
                continue
            for f in fields:
                if f in rec:
                    sums[f][0] += rec[f]
                    sums[f][1] += 1
        for f in fields:
            s_, n = sums[f]
            if not n:
                out[f].append(None)
            elif f == "p":
                out[f].append(round(s_ / n * 0.750062, 1))   # гПа -> мм рт. ст.
            else:
                out[f].append(round(s_ / n, 1))
    return out


async def history_handler(request):
    def arg(name, default, lo, hi):
        try:
            return max(lo, min(hi, int(request.query.get(name, default))))
        except ValueError:
            return default

    hours = arg("hours", 24, 1, 720)                # сутки, неделя 168, месяц 720
    points = arg("points", 144, 12, 288)
    fields = [f for f in request.query.get("fields", "t,h,p").split(",") if f in ("t", "h", "p")]
    step = max(1, hours * 60 // points)             # минут в одной точке
    end = int(time.time() // 60) + 1                # следующая минута — правая граница
    start = end - step * points
    out = history_series(start, step, points, fields)
    return web.json_response({"end": end * 60, "step": step * 60, "points": points, **out})


# ---------- Клиенты (часы) ----------
STARTED = time.time()
CLIENTS = {}   # ip -> {"agent": "DIYClock/2.0.0+17", "last_seen": unixtime}


def note_client(request):
    ip = request.remote or "?"
    agent = request.headers.get("User-Agent", "?")
    prev = CLIENTS.get(ip)
    if prev is None or prev["agent"] != agent:
        log.info("клиент %s: %s", ip, agent)
    CLIENTS[ip] = {"agent": agent, "last_seen": time.time()}


# ---------- HTTP ----------
async def clock_handler(request):
    note_client(request)
    return web.json_response({
        "ts": int(time.time()),
        "balance": section("balance", lambda b: {"val": b, "low": b < LOW_BALANCE}),
        "weather": section("weather", lambda w: {k: w[k] for k in CLOCK_WEATHER_KEYS if k in w}),
        "rates": section("rates"),
        "commodities": section("commodities"),
        "crypto": section("crypto"),
        "losses": section("losses"),
        "net": net_summary(),
    })


def host_info():
    """Аптайм и нагрузка роутера, на котором работает сервер."""
    info = {"uptime": None, "load": None}
    try:
        with open("/proc/uptime") as f:
            info["uptime"] = int(float(f.read().split()[0]))
        with open("/proc/loadavg") as f:
            info["load"] = float(f.read().split()[0])
    except (OSError, ValueError, IndexError):
        pass
    return info


async def net_handler(request):
    """Результаты Internet checker. ?force=1 — проверить заново прямо сейчас (несколько секунд)."""
    note_client(request)
    if request.query.get("force") == "1" and time.time() - NetState.updated > 5:
        await net_refresh(request.app["session"])
    return web.json_response({**net_summary(), "host": host_info(), "checks": [
        {"name": r["name"], "ok": r["ok"], "ms": r["ms"], "err": r["err"]} for r in NetState.results
    ]})


async def speed_handler(request):
    """GET — состояние теста скорости; POST — запустить (если уже идёт — просто состояние)."""
    note_client(request)
    if request.method == "POST" and not Speed.running:
        Speed.running = True                      # сразу, чтобы второй POST не запустил ещё один
        Speed.task = asyncio.create_task(speed_run(request.app["session"]))
    return web.json_response(speed_state())


async def ookla_handler(request):
    """GET — состояние Speedtest by Ookla; POST — запустить (если уже идёт — просто состояние)."""
    note_client(request)
    if request.method == "POST" and not Ookla.running:
        Ookla.running = True
        Ookla.task = asyncio.create_task(ookla_run())
    return web.json_response(ookla_state())


def schedule_reboot():
    """Перезагрузка хоста через 2 секунды: ответ часам успевает уйти."""
    asyncio.get_running_loop().call_later(2, lambda: subprocess.Popen(REBOOT_CMD.split()))


async def reboot_handler(request):
    """Перезагрузка роутера с часов. Только POST с заголовком X-Token = REBOOT_TOKEN из server.conf;
    без REBOOT_TOKEN перезагрузка выключена (иначе её мог бы дёрнуть любой гость в сети)."""
    note_client(request)
    if not REBOOT_TOKEN:
        return web.json_response({"ok": False, "err": "Перезагрузка выключена на сервере"}, status=403)
    if not hmac.compare_digest(request.headers.get("X-Token", "").encode("utf-8", "replace"),
                               REBOOT_TOKEN.encode("utf-8")):
        log.warning("перезагрузка: неверный токен от %s", request.remote)
        return web.json_response({"ok": False, "err": "Неверный токен"}, status=403)
    log.warning("перезагрузка роутера по запросу %s (%s)", request.remote,
                request.headers.get("User-Agent", "?"))
    # ответить часам и только потом перезагрузиться
    schedule_reboot()
    return web.json_response({"ok": True})


async def status_handler(request):
    now = time.time()
    return web.json_response({
        "version": __version__,
        "uptime": int(now - STARTED),
        "sources": {
            name: {"age": s.age(), "error": s.error, "interval": s.interval}
            for name, s in SOURCES.items()
        },
        "history_minutes": len(SENSORS),
        "clients": {
            ip: {"agent": c["agent"], "seen_ago": int(now - c["last_seen"])}
            for ip, c in CLIENTS.items()
        },
    })


async def legacy_handler(request):
    note_client(request)
    b = SOURCES["balance"].data
    return web.json_response({"status": "ok" if b is not None else "error",
                              "balance": b if b is not None else 0.0})


async def on_startup(app):
    ensure_data_dir()
    load_sources()
    app["session"] = aiohttp.ClientSession(
        headers=DEFAULT_HEADERS, timeout=aiohttp.ClientTimeout(total=15)
    )
    app["tasks"] = [asyncio.create_task(run_source(src, app["session"])) for src in SOURCES.values()]
    history_load()
    app["tasks"].append(asyncio.create_task(history_saver()))
    app["tasks"].append(asyncio.create_task(net_loop(app["session"])))


async def on_cleanup(app):
    for t in app["tasks"]:
        t.cancel()
    await asyncio.gather(*app["tasks"], return_exceptions=True)
    await app["session"].close()
    history_prune()
    history_save()


def register_legacy_json_routes(app):
    """Временные JSON-маршруты /api/v1 для VPS до T-055; RPi их не включает."""
    app.router.add_get("/api/v1/clock", clock_handler)
    app.router.add_get("/api/v1/status", status_handler)
    app.router.add_get("/api/balance", legacy_handler)
    app.router.add_get("/api/v1/quote", quote_handler)
    app.router.add_post("/api/v1/sensors", sensors_handler)
    app.router.add_get("/api/v1/history", history_handler)
    app.router.add_get("/api/v1/net", net_handler)
    app.router.add_post("/api/v1/reboot", reboot_handler)
    app.router.add_get("/api/v1/speed", speed_handler)
    app.router.add_post("/api/v1/speed", speed_handler)
    app.router.add_get("/api/v1/ookla", ookla_handler)
    app.router.add_get("/api/v1/day", day_handler)
    app.router.add_get("/api/v1/forecast", forecast_handler)
    app.router.add_post("/api/v1/ookla", ookla_handler)


def make_app(legacy_json=True):
    app = web.Application()
    if legacy_json:
        register_legacy_json_routes(app)
    binary_api.register_routes(app, sys.modules[__name__])
    app.on_startup.append(on_startup)
    app.on_cleanup.append(on_cleanup)
    return app


app = make_app()

if __name__ == "__main__":
    log.info("clock server v%s on http://%s:%d", __version__, HOST, PORT)
    web.run_app(app, host=HOST, port=PORT, print=None)
