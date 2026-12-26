"""Сводка CLOCK и FORECAST: точные смещения, масштабы, отсутствия и маршруты /api/v2."""
import os
import struct
import types
import unittest

from aiohttp import web
from aiohttp.test_utils import TestClient, TestServer

import binary_api as b
import clock_protocol as p

os.environ.setdefault("BILL_LOGIN", "test")
os.environ.setdefault("BILL_PASSWORD", "test")


def sec(data, ok=True, age=12):
    return {"ok": ok, "age": age, "data": data}


def sample_sections():
    return {
        "balance": sec(12.345, age=5),
        "weather": sec({
            "temp": 12, "icon": "rain", "desc": "дождь",
            "rise": "06:58", "set": "17:21", "code": 63,
        }, age=60),
        "rates": sec({
            "usd": {"val": 92.5, "chg": -0.25, "pct": -0.27},
            "eur": {"val": 101.2, "chg": 0.1, "pct": 0.1},
            "cny": {"val": 12.8, "chg": 0.01, "pct": 0.08},
            "eur_usd": {"val": 1.0939, "pct": 0.15},
            "usd_cny": {"val": 7.2266, "pct": 0.02},
        }),
        "commodities": sec({
            "brent": {"val": 72.1, "pct": -0.5},
            "wti": {"val": 68.4, "pct": -0.4},
            "gas": {"val": 3.2, "pct": 1.2},
            "heating": {"val": 2.1, "pct": 0.3},
        }, ok=False),
        "crypto": sec({
            "btc": {"val": 95000.0, "pct": 2.5},
            "eth": {"val": 3200.0, "pct": 1.1},
            "sol": {"val": 180.0, "pct": -0.2},
            "ton": {"val": 5.5, "pct": 0.0},
        }),
        "losses": sec({
            "day": 1400,
            "personnel": {"total": 750000, "inc": 1200},
            "tanks": {"total": 9500, "inc": 5},
            "apv": {"total": 20000, "inc": 10},
            "artillery": {"total": 21000, "inc": 3},
            "uav": {"total": 30000, "inc": 20},
        }),
    }


class ClockPayloadTests(unittest.TestCase):
    def test_exact_length_offsets_and_scales(self):
        payload = b.encode_clock(
            ts=1700000000, **sample_sections(),
            net={"state": "partial", "ok": 7, "total": 8, "age": 30},
            low_balance=100,
        )
        self.assertEqual(len(payload), b.CLOCK_PAYLOAD_SIZE)
        self.assertEqual(payload[0:4], struct.pack("<I", 1700000000))
        self.assertEqual(tuple(payload[4:8]), (2, 7, 8, 0))
        self.assertEqual(struct.unpack_from("<i", payload, 8)[0], 30)

        # Баланс: ok+has+low, значение 12.345 * 10000, резерв нулевой.
        self.assertEqual(struct.unpack_from("<BBi", payload, 12),
                         (0b111, 0, 5))
        self.assertEqual(struct.unpack_from("<i", payload, 18)[0], 123450)
        self.assertEqual(payload[22:24], b"\0\0")

        # Погода: temp @30, icon @32, rise/set @34/36 в минутах, desc @38.
        self.assertEqual(struct.unpack_from("<BBi", payload, 24),
                         (0b11, 0, 60))
        self.assertEqual(struct.unpack_from("<h", payload, 30)[0], 12)
        self.assertEqual(payload[32], 5)
        self.assertEqual(struct.unpack_from("<HH", payload, 34), (418, 1041))
        self.assertEqual(payload[38:86], p.fit_utf8_bytes("дождь", 48))

        # Курсы: запись 14 байт, отсутствующий chg — NO_VALUE_I32.
        self.assertEqual(struct.unpack_from("<BBi", payload, 86),
                         (0b11, 0, 12))
        flags, pad, val, chg, pct = struct.unpack_from("<BBiii", payload, 92)
        self.assertEqual((flags, pad, val, chg, pct),
                         (1, 0, 925000, -25, -27))
        flags, pad, val, chg, pct = struct.unpack_from("<BBiii", payload, 92 + 3 * 14)
        self.assertEqual((flags, val, chg, pct),
                         (1, 10939, p.NO_VALUE_I32, 15))

        # Товары (ok=false, has=true), крипта, потери.
        self.assertEqual(struct.unpack_from("<BBi", payload, 162),
                         (0b10, 0, 12))
        self.assertEqual(struct.unpack_from("<BBiii", payload, 168),
                         (1, 0, 721000, p.NO_VALUE_I32, -50))
        self.assertEqual(struct.unpack_from("<BBi", payload, 224),
                         (0b11, 0, 12))
        self.assertEqual(struct.unpack_from("<BBiii", payload, 230),
                         (1, 0, 950000000, p.NO_VALUE_I32, 250))
        self.assertEqual(struct.unpack_from("<BBi", payload, 286),
                         (0b11, 0, 12))
        self.assertEqual(struct.unpack_from("<i", payload, 292)[0], 1400)
        self.assertEqual(struct.unpack_from("<ii", payload, 296), (750000, 1200))
        self.assertEqual(struct.unpack_from("<ii", payload, 296 + 4 * 8), (30000, 20))

    def test_missing_sections_and_net_states(self):
        empty = {"ok": False, "age": None, "data": None}
        payload = b.encode_clock(
            ts=5,
            balance=empty, weather=empty, rates=empty, commodities=empty,
            crypto=empty, losses=empty,
            net={"state": "unknown", "ok": 0, "total": 0, "age": None},
        )
        self.assertEqual(len(payload), b.CLOCK_PAYLOAD_SIZE)
        self.assertEqual(tuple(payload[4:8]), (0, 0, 0, 0))
        self.assertEqual(struct.unpack_from("<i", payload, 8)[0], -1)
        for offset in (12, 24, 86, 162, 224, 286):
            self.assertEqual(struct.unpack_from("<BBi", payload, offset), (0, 0, -1))
        self.assertEqual(payload[18:24], b"\0" * 6)
        self.assertEqual(payload[30:86], b"\0" * 56)
        self.assertEqual(payload[292:336], b"\0" * 44)

        for name, code in b.NET_STATE_CODES.items():
            data = b.encode_clock(
                ts=1, balance=empty, weather=empty, rates=empty,
                commodities=empty, crypto=empty, losses=empty,
                net={"state": name, "ok": 1, "total": 2, "age": 0},
            )
            self.assertEqual(data[4], code)

    def test_balance_low_flag_and_missing_weather_values(self):
        empty = {"ok": False, "age": None, "data": None}
        low = b.encode_clock(
            ts=1,
            balance=sec(50.0, age=1),
            weather=sec({"temp": None, "icon": "нет", "desc": ""}),
            rates=empty, commodities=empty, crypto=empty, losses=empty,
            net={}, low_balance=100,
        )
        self.assertEqual(low[12], 0b111)
        self.assertEqual(struct.unpack_from("<i", low, 18)[0], 500000)
        self.assertEqual(low[24], 0b11)
        self.assertEqual(struct.unpack_from("<h", low, 30)[0], p.NO_VAL_I16)
        self.assertEqual(low[32], 0)
        self.assertEqual(struct.unpack_from("<HH", low, 34),
                         (p.NO_TIME_U16, p.NO_TIME_U16))

        rich = b.encode_clock(
            ts=1, balance=sec(150.0, age=1), weather=empty,
            rates=empty, commodities=empty, crypto=empty, losses=empty,
            net={}, low_balance=100,
        )
        self.assertEqual(rich[12], 0b011)
        self.assertEqual(struct.unpack_from("<i", rich, 18)[0], 1500000)

    def test_icon_and_time_mapping(self):
        self.assertEqual([b.icon_code(n) for n in
                          ("unknown", "sun", "moon", "cloud", "fog", "rain", "snow", "storm")],
                         list(range(8)))
        self.assertEqual(b.icon_code("нет"), 0)
        self.assertEqual(b.hhmm_minutes("00:00"), 0)
        self.assertEqual(b.hhmm_minutes("23:59"), 1439)
        self.assertEqual(b.hhmm_minutes("24:00"), p.NO_TIME_U16)
        self.assertEqual(b.hhmm_minutes("06:60"), p.NO_TIME_U16)
        self.assertEqual(b.hhmm_minutes(""), p.NO_TIME_U16)
        self.assertEqual(b.hhmm_minutes(None), p.NO_TIME_U16)


class ForecastPayloadTests(unittest.TestCase):
    def test_exact_layout_scales_and_hours_limit(self):
        hours = [{"h": f"{9 + i:02d}:00", "t": i, "p": 10 + i,
                  "i": "cloud"} for i in range(9)]
        payload = b.encode_forecast({
            "temp": 12, "feels": 10, "hum": 65, "tmax": 15, "tmin": 4,
            "pop": 40, "press": 750, "wind": 3.4, "gust": 7.2,
            "uv": 2.5, "psum": 0.3, "daylen": 43200, "icon": "rain",
            "desc": "дождь", "wdir": "СВ", "rise": "06:58", "set": "17:21",
            "hours": hours,
        })
        self.assertEqual(len(payload), b.FORECAST_PAYLOAD_SIZE)
        self.assertEqual(struct.unpack_from("<11h", payload, 0),
                         (12, 10, 65, 15, 4, 40, 750, 34, 72, 25, 3))
        self.assertEqual(struct.unpack_from("<I", payload, 22)[0], 43200)
        self.assertEqual((payload[26], payload[27]), (5, 8))
        self.assertEqual(payload[28:36], p.fit_utf8_bytes("СВ", 8))
        self.assertEqual(payload[36:84], p.fit_utf8_bytes("дождь", 48))
        self.assertEqual(struct.unpack_from("<HH", payload, 84), (418, 1041))
        first = struct.unpack_from("<HhhBB", payload, 88)
        self.assertEqual(first, (9 * 60, 0, 10, 3, 0))
        eighth = struct.unpack_from("<HhhBB", payload, 88 + 7 * 8)
        self.assertEqual(eighth, (16 * 60, 7, 17, 3, 0))

    def test_missing_values_and_empty_hours(self):
        payload = b.encode_forecast({})
        self.assertEqual(len(payload), b.FORECAST_PAYLOAD_SIZE)
        self.assertEqual(struct.unpack_from("<11h", payload, 0),
                         (p.NO_VAL_I16,) * 11)
        self.assertEqual(struct.unpack_from("<I", payload, 22)[0], 0)
        self.assertEqual((payload[26], payload[27]), (0, 0))
        self.assertEqual(payload[28:36], b"\0" * 8)
        self.assertEqual(payload[36:84], b"\0" * 48)
        self.assertEqual(struct.unpack_from("<HH", payload, 84),
                         (p.NO_TIME_U16, p.NO_TIME_U16))
        self.assertEqual(payload[88:], b"\0" * 64)


class FakeBackend:
    LOW_BALANCE = 100

    def __init__(self):
        self.sections = sample_sections()
        self.net = {"state": "ok", "ok": 8, "total": 8, "age": 15}
        self.time = types.SimpleNamespace(time=lambda: 1700000000.9)
        self.noted = []

    def note_client(self, request):
        self.noted.append(request.remote)

    def section(self, name):
        return self.sections.get(name, sec(None, ok=False, age=None))

    def net_summary(self):
        return self.net


class EndpointTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.backend = FakeBackend()
        app = web.Application()
        b.register_routes(app, self.backend)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()

    async def test_clock_endpoint_binary_frame(self):
        response = await self.client.get("/api/v2/clock")
        self.assertEqual(response.status, 200)
        self.assertEqual(response.headers["Content-Type"], b.CONTENT_TYPE)
        self.assertIsNone(response.headers.get("Transfer-Encoding"))
        raw = await response.read()
        self.assertEqual(int(response.headers["Content-Length"]), len(raw))
        frames = p.parse_response(raw)
        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertEqual(frame.frame_type, p.FrameType.CLOCK)
        self.assertEqual(frame.revision, 1700000000)
        self.assertTrue(frame.last)
        expected = b.encode_clock(
            ts=1700000000, **self.backend.sections, net=self.backend.net,
            low_balance=100,
        )
        self.assertEqual(frame.payload, expected)
        self.assertEqual(len(self.backend.noted), 1)

    async def test_forecast_endpoint_and_revision(self):
        response = await self.client.get("/api/v2/forecast")
        self.assertEqual(response.status, 200)
        raw = await response.read()
        frame = p.parse_response(raw)[0]
        self.assertEqual(frame.frame_type, p.FrameType.FORECAST)
        self.assertEqual(frame.revision, 1700000000 - 60)
        self.assertEqual(frame.payload,
                         b.encode_forecast(self.backend.sections["weather"]["data"]))
        self.assertTrue(frame.last)

    async def test_forecast_without_data_is_404_error(self):
        self.backend.sections["weather"] = sec(None, ok=False, age=None)
        response = await self.client.get("/api/v2/forecast")
        self.assertEqual(response.status, 404)
        raw = await response.read()
        frame = p.parse_frame(raw)
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual(p.unpack_value(frame.payload),
                         (int(p.ErrorCode.NO_DATA), 0))


class WiringTests(unittest.TestCase):
    def test_server_registers_binary_clock_and_forecast(self):
        import server
        paths = {r.resource.canonical for r in server.app.router.routes() if r.resource}
        self.assertIn("/api/v2/clock", paths)
        self.assertIn("/api/v2/forecast", paths)


if __name__ == "__main__":
    unittest.main()
