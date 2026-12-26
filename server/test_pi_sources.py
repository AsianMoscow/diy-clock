"""Проверки совместимости сборщика и безопасного отказа источника."""
import asyncio
import os
import unittest
from unittest.mock import patch

os.environ.setdefault("BILL_LOGIN", "test")
os.environ.setdefault("BILL_PASSWORD", "test")

from aiohttp.test_utils import TestClient, TestServer
import server
import pi_sources


class CollectorTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.client = TestClient(TestServer(pi_sources.create_app()))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()

    async def test_weather_and_unknown(self):
        async def sample(session):
            return {"temp": 12, "icon": "sun"}

        with patch.object(server.SOURCES["weather"], "fetch", sample):
            response = await self.client.get("/weather")
            self.assertEqual(await response.json(), {"temp": 12, "icon": "sun"})
        self.assertEqual((await self.client.get("/unknown")).status, 404)

    async def test_source_error(self):
        async def fail(session):
            raise ValueError("недоступно")

        with patch.object(server.SOURCES["losses"], "fetch", fail):
            self.assertEqual((await self.client.get("/losses")).status, 503)

    async def test_relay_failure_preserves_cache(self):
        source = server.Source("weather", None)
        source.data, source.updated = {"temp": 17}, 123
        with patch.object(server, "PI_SOURCE_URL", str(self.client.make_url("")).rstrip("/")):
            with patch.object(server, "RETRY_AFTER_ERROR", 3600):
                with patch.object(server.SOURCES["weather"], "fetch", side_effect=ValueError("error")):
                    async with server.aiohttp.ClientSession() as session:
                        task = asyncio.create_task(server.run_source(source, session))
                        for _ in range(100):
                            if source.error:
                                break
                            await asyncio.sleep(.01)
                        task.cancel()
                        await asyncio.gather(task, return_exceptions=True)
        self.assertEqual(source.data, {"temp": 17})
        self.assertEqual(source.updated, 123)
        self.assertIsNotNone(source.error)
