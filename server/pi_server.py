#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""RPi: полный API часов и прежний relay погоды/потерь в одном сервисе.

Основной bind — LAN-адрес из HOST/PORT (server.conf), дополнительный —
loopback LEGACY_HOST/LEGACY_PORT для обратного SSH-туннеля VPS. Оба используют
один сборщик SOURCES: обработчики /weather и /losses отдают последний удачный
кэш и не запускают отдельный сбор.
"""
from __future__ import annotations

import asyncio
import os
import signal

from aiohttp import web

import server

LEGACY_SOURCES = ("weather", "losses")
LEGACY_HOST = os.environ.get("LEGACY_HOST", "127.0.0.1")
LEGACY_PORT = int(os.environ.get("LEGACY_PORT", "18181"))


def add_legacy_routes(app, backend=None):
    """Добавляет /weather и /losses поверх полного API; повторный вызов безопасен."""
    backend = backend or server
    existing = {route.resource.canonical for route in app.router.routes()
                if route.resource is not None}

    def make_handler(name):
        async def handler(_request):
            src = backend.SOURCES[name]
            if src.data is None:
                raise web.HTTPServiceUnavailable(text="Данных пока нет")
            return web.json_response(src.data)

        handler.__name__ = f"legacy_{name}"
        return handler

    for name in LEGACY_SOURCES:
        path = f"/{name}"
        if path not in existing:
            app.router.add_get(path, make_handler(name))
    return app


def add_week_worker(app, backend=None):
    """Один писатель week.json в DATA_DIR: сборщик недели живёт в процессе API RPi."""
    backend = backend or server

    def is_worker(cb):
        return getattr(cb, "__name__", "") == "start_week_worker"

    if any(is_worker(cb) for cb in app.on_startup):
        return app

    async def start_week_worker(_app):
        import week
        from aiohttp import ClientSession, ClientTimeout

        path = backend.WEEK_FILE
        cache = week.load_cache(path)

        async def loop():
            async with ClientSession(timeout=ClientTimeout(total=15)) as session:
                await week.update(session, cache, path)

        _app.setdefault("tasks", []).append(asyncio.create_task(loop()))

    app.on_startup.append(start_week_worker)
    return app


def build_app():
    # RPi обслуживает только /api/v2 и служебные /weather, /losses для туннеля VPS.
    app = server.make_app(legacy_json=False)
    return add_week_worker(add_legacy_routes(app, server), server)


def bindings():
    return [(server.HOST, server.PORT), (LEGACY_HOST, LEGACY_PORT)]


async def serve(app, addresses):
    runner = web.AppRunner(app)
    await runner.setup()
    loop = asyncio.get_running_loop()
    stop = asyncio.Event()
    signals = (signal.SIGINT, signal.SIGTERM)
    installed = []
    try:
        for host, port in addresses:
            await web.TCPSite(runner, host=host, port=port).start()
            server.log.info("слушаю http://%s:%d", host, port)
        for sig in signals:
            try:
                loop.add_signal_handler(sig, stop.set)
                installed.append(sig)
            except (NotImplementedError, RuntimeError):
                pass
        await stop.wait()
    finally:
        for sig in installed:
            loop.remove_signal_handler(sig)
        await runner.cleanup()


def main():
    asyncio.run(serve(build_app(), bindings()))


if __name__ == "__main__":
    main()
