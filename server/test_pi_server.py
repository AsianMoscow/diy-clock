"""Единый сервис RPi: полный API и legacy relay из одного сборщика."""
import types
import unittest

import os

os.environ.setdefault("BILL_LOGIN", "test")
os.environ.setdefault("BILL_PASSWORD", "test")

from aiohttp import web
from aiohttp.test_utils import TestClient, TestServer

import pi_server
import server


class FakeBackend:
    def __init__(self):
        self.SOURCES = {
            "weather": types.SimpleNamespace(data={"temp": 12}, error=None),
            "losses": types.SimpleNamespace(data=None, error=None),
        }


class LegacyRoutesTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.backend = FakeBackend()
        app = web.Application()
        pi_server.add_legacy_routes(app, self.backend)
        pi_server.add_legacy_routes(app, self.backend)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()

    async def test_cache_and_missing(self):
        response = await self.client.get("/weather")
        self.assertEqual(response.status, 200)
        self.assertEqual(await response.json(), {"temp": 12})
        response = await self.client.get("/losses")
        self.assertEqual(response.status, 503)
        response = await self.client.get("/unknown")
        self.assertEqual(response.status, 404)

    async def test_last_good_cache_survives_error(self):
        self.backend.SOURCES["weather"].error = "источник недоступен"
        response = await self.client.get("/weather")
        self.assertEqual(response.status, 200)
        self.assertEqual(await response.json(), {"temp": 12})


class CombinedAppTests(unittest.TestCase):
    def test_full_api_and_legacy_in_one_app(self):
        app = pi_server.build_app()
        routes = len(app.router.routes())
        pi_server.build_app()
        self.assertEqual(len(app.router.routes()), routes)
        paths = {route.resource.canonical for route in app.router.routes()}
        for path in ("/api/v2/clock", "/api/v2/forecast", "/api/v2/history",
                     "/weather", "/losses"):
            self.assertIn(path, paths)
        self.assertNotIn("/api/v1/clock", paths)
        self.assertNotIn("/api/balance", paths)
        self.assertIn("/api/v1/clock",
                      {r.resource.canonical for r in server.app.router.routes()})

    def test_bindings_default_loopback_legacy(self):
        addresses = pi_server.bindings()
        self.assertEqual(addresses[1], ("127.0.0.1", 18181))
        self.assertEqual(addresses[0], (server.HOST, server.PORT))


if __name__ == "__main__":
    unittest.main()
