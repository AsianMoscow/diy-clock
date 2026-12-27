# SPDX-License-Identifier: GPL-3.0-only
"""Семь завершённых дней: даты сводок и региональная оценка погоды."""
import asyncio
import json
import logging
import os
from collections import Counter
from datetime import datetime, timedelta
from pathlib import Path
from zoneinfo import ZoneInfo

from aiohttp import ClientSession, ClientTimeout, web

KYIV = ZoneInfo("Europe/Kyiv")
CACHE = Path(os.getenv("STATE_DIRECTORY", ".")) / "week.json"
REPORT = "https://russianwarship.rip/api/v2/statistics/"
METEO = "https://api.open-meteo.com/v1/forecast"
# Донецк, Краматорск, Мариуполь, Покровск, Бахмут
POINTS = [(48.00, 37.80), (48.72, 37.55), (47.10, 37.55),
          (48.28, 37.18), (48.59, 38.00)]


def dates():
    today = datetime.now(KYIV).date()
    return [(today - timedelta(days=i)).isoformat() for i in range(7, 0, -1)]


def icon(code):
    if code in (0, 1):
        return "sun"
    if code in (2, 3):
        return "cloud"
    if code in (45, 48):
        return "fog"
    if code in (71, 73, 75, 77, 85, 86):
        return "snow"
    if code in (95, 96, 99):
        return "storm"
    if code in (51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82):
        return "rain"
    return None


async def report(session, day):
    async with session.get(REPORT + day) as response:
        response.raise_for_status()
        data = (await response.json(content_type=None))["data"]
    value = data["increase"]["personnel_units"]
    if data["date"] != day or type(value) is not int or not 0 <= value <= 99999:
        raise ValueError(day)
    return value


async def weather(session, days):
    params = dict(latitude=",".join(str(x) for x, _ in POINTS),
                  longitude=",".join(str(y) for _, y in POINTS),
                  daily="weather_code,temperature_2m_mean", timezone=KYIV.key,
                  start_date=days[0], end_date=days[-1])
    async with session.get(METEO, params=params) as response:
        response.raise_for_status()
        points = await response.json()
    samples = {day: [] for day in days}
    for point in points:
        daily = point.get("daily") or {}
        for day, temp, code in zip(daily.get("time", []), daily.get("temperature_2m_mean", []),
                                   daily.get("weather_code", [])):
            if day in samples and isinstance(temp, (float, int)) and -70 < temp < 70 and icon(code):
                samples[day].append((temp, icon(code)))
    result = {}
    for day, values in samples.items():
        if len(values) >= 3:
            result[day] = {"t": round(sum(t for t, _ in values) / len(values)),
                           "i": Counter(i for _, i in values).most_common(1)[0][0]}
    return result


def rows(days, cache):
    return [dict(date=day, **cache.get(day, {})) for day in days]


def load_cache(path=None):
    path = Path(path) if path is not None else CACHE
    cache = {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(data, dict):
            cache.update({k: v for k, v in data.items() if isinstance(v, dict)})
    except (OSError, ValueError):
        pass
    return cache


async def refresh_once(session, cache, path=None):
    """Один проход сбора; ошибки источников не затирают прежние значения."""
    path = Path(path) if path is not None else CACHE
    days = dates()
    try:
        fresh = {day: cache.get(day, {}).copy() for day in days}
        pending = [day for day in days if "n" not in fresh[day] or day == days[-1]]
        results = await asyncio.gather(weather(session, days),
                                       *(report(session, day) for day in pending),
                                       return_exceptions=True)
        for name, result in zip(["weather", *pending], results):
            if isinstance(result, Exception):
                logging.warning("%s: %s", name, result)
            elif name == "weather":
                for day, values in result.items():
                    fresh[day].update(values)
            else:
                fresh[name]["n"] = result
        cache.clear()
        cache.update(fresh)
        path.parent.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(cache), encoding="utf-8")
        tmp.replace(path)
    except Exception:
        logging.exception("Ошибка обновления")


async def update(session, cache, path=None):
    while True:
        await refresh_once(session, cache, path)
        midnight = datetime.now(KYIV).replace(hour=0, minute=0, second=0, microsecond=0) + timedelta(days=1)
        await asyncio.sleep(min(3600, max(1, midnight.timestamp() - datetime.now().timestamp() + 1)))


def application():
    cache = load_cache(CACHE)

    async def worker(app):
        async with ClientSession(timeout=ClientTimeout(total=15)) as session:
            task = asyncio.create_task(update(session, cache))
            yield
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)

    async def week(request):
        return web.json_response({"days": rows(dates(), cache)})

    app = web.Application()
    app.cleanup_ctx.append(worker)
    app.router.add_get("/api/v1/week", week)
    return app


if __name__ == "__main__":
    web.run_app(application(), host="0.0.0.0", port=8098, access_log=None)
