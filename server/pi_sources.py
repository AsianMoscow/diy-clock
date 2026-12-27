#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Локальный сбор погоды и потерь для сервера часов через SSH-туннель."""
import asyncio
import os

# Импорт существующих адаптеров не должен требовать учётную запись биллинга.
os.environ.setdefault("BILL_LOGIN", "unused")
os.environ.setdefault("BILL_PASSWORD", "unused")

import aiohttp
from aiohttp import web
import server


async def collect(request):
    name = request.match_info["name"]
    if name not in ("weather", "losses"):
        raise web.HTTPNotFound()
    try:
        result = await server.SOURCES[name].fetch(request.app["session"])
    except asyncio.CancelledError:
        raise
    except Exception:
        server.log.exception("[%s] ошибка сбора на RPi", name)
        raise web.HTTPServiceUnavailable(text="Источник недоступен")
    return web.json_response(result)


async def startup(app):
    app["session"] = aiohttp.ClientSession(
        headers=server.DEFAULT_HEADERS, timeout=aiohttp.ClientTimeout(total=15)
    )


async def cleanup(app):
    await app["session"].close()


def create_app():
    app = web.Application(client_max_size=1024)
    app.router.add_get("/{name}", collect)
    app.on_startup.append(startup)
    app.on_cleanup.append(cleanup)
    return app

if __name__ == "__main__":
    web.run_app(create_app(), host="127.0.0.1", port=int(os.environ.get("PI_SOURCE_PORT", "18181")))
