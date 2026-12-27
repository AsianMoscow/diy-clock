"""Сеть, скорость, состояние, датчики и перезагрузка: точные кадры и маршруты /api/v2."""
import asyncio
import struct
import types
import unittest

from aiohttp import web
from aiohttp.test_utils import TestClient, TestServer

import binary_api as b
import clock_protocol as p


class NetPayloadTests(unittest.TestCase):
    def test_net_info_exact_and_missing(self):
        payload = b.encode_net_info(
            {"state": "partial", "ok": 2, "total": 3, "age": 7},
            {"uptime": 1234, "load": 0.25},
        )
        self.assertEqual(len(payload), b.NET_INFO_SIZE)
        self.assertEqual(payload, struct.pack("<BBBBiii", 2, 2, 3, 0, 7, 1234, 25))
        self.assertEqual(
            b.encode_net_info(None, None),
            struct.pack("<BBBBiii", 0, 0, 0, 0, -1, -1, -1),
        )
        self.assertEqual(b.encode_net_info({"state": 3}, {})[0], 3)

    def test_net_check_exact_flags_and_truncation(self):
        payload = b.encode_net_check(1, 2, {
            "name": "Яндекс", "ok": True, "ms": 12, "err": "",
        })
        self.assertEqual(
            struct.unpack_from("<BBBBhBB", payload, 0),
            (1, 2, 3, len("Яндекс".encode()), 12, 0, 0),
        )
        self.assertEqual(payload[8:], "Яндекс".encode())

        missing = b.encode_net_check(0, 1, {"name": "x"})
        self.assertEqual(
            struct.unpack_from("<BBBBhBB", missing, 0),
            (0, 1, 0, 1, p.NO_VAL_I16, 0, 0),
        )
        long_check = {"name": "🌍" * 100, "ok": False, "ms": None,
                      "err": "я" * 100}
        payload = b.encode_net_check(0, 1, long_check)
        head = struct.unpack_from("<BBBBhBB", payload, 0)
        name = payload[8:8 + head[3]]
        err = payload[8 + head[3]:]
        self.assertLessEqual(len(name), 39)
        self.assertLessEqual(len(err), 31)
        name.decode("utf-8")
        err.decode("utf-8")
        self.assertEqual(head[2], 0)
        for index, count in ((0, 0), (0, 9), (2, 2), (-1, 1)):
            with self.assertRaises(ValueError):
                b.encode_net_check(index, count, {})


class SpeedOoklaStatusPayloadTests(unittest.TestCase):
    def test_speed_exact_and_absent(self):
        payload = b.encode_speed({
            "running": True, "done": False, "cur": 12.5, "avg": 45.5,
            "mb": 78.5, "sec": 1.5, "err": "таймаут",
        })
        err = "таймаут".encode()
        self.assertEqual(payload[:b.SPEED_BASE_SIZE],
                         struct.pack("<BBiiiiBB", 1, 0, 125, 455, 785, 15, len(err), 0))
        self.assertEqual(payload[b.SPEED_BASE_SIZE:], err)
        empty = b.encode_speed({})
        self.assertEqual(
            struct.unpack_from("<BBiiiiBB", empty, 0),
            (0, 0, p.NO_VALUE_I32, p.NO_VALUE_I32, p.NO_VALUE_I32,
             p.NO_VALUE_I32, 0, 0),
        )
        long_err = b.encode_speed({"err": "я" * 100})[b.SPEED_BASE_SIZE:]
        self.assertLessEqual(len(long_err), 79)
        long_err.decode("utf-8")

    def test_ookla_exact_phase_progress_and_strings(self):
        payload = b.encode_ookla({
            "running": True, "done": False, "phase": "download",
            "progress": 0.37, "ping": 12.3, "jitter": 1.2, "dl": 95.4,
            "ul": None, "loss": None, "server": "Srv", "isp": "ISP", "err": "",
        })
        self.assertEqual(
            struct.unpack_from("<BBHiiiiiHHBBBB", payload, 0),
            (1, 3, 0, 123, 12, 954, p.NO_VALUE_I32, p.NO_VALUE_I32,
             3700, 0, 3, 3, 0, 0),
        )
        self.assertEqual(payload[b.OOKLA_BASE_SIZE:], b"SrvISP")
        phases = {"": 0, "start": 1, "ping": 2, "download": 3,
                  "upload": 4, "done": 5, "bad": 0}
        for name, code in phases.items():
            out = b.encode_ookla({"phase": name})
            self.assertEqual(struct.unpack_from("<BBH", out, 0)[1], code)
        clamped = b.encode_ookla({"progress": 2})
        self.assertEqual(struct.unpack_from("<H", clamped, 24)[0], 10000)
        clamped = b.encode_ookla({"progress": -1})
        self.assertEqual(struct.unpack_from("<H", clamped, 24)[0], 0)
        long_state = b.encode_ookla({
            "server": "с" * 100, "isp": "я" * 100, "err": "🌍" * 100,
        })
        a, i, e = struct.unpack_from("<BBB", long_state, 28)
        body = long_state[b.OOKLA_BASE_SIZE:]
        self.assertLessEqual(a, 63)
        self.assertLessEqual(i, 47)
        self.assertLessEqual(e, 79)
        body[:a].decode("utf-8")
        body[a:a + i].decode("utf-8")
        body[a + i:a + i + e].decode("utf-8")

    def test_status_exact_and_truncation(self):
        payload = b.encode_status("4.9.9-dev", 100)
        self.assertEqual(payload, struct.pack("<BBBBI", 1, 0, 9, 0, 100) + b"4.9.9-dev")
        long_version = "я" * 100
        payload = b.encode_status(long_version, 0)
        length = payload[2]
        self.assertLessEqual(length, 63)
        payload[8:].decode("utf-8")


class SensorsDecodeTests(unittest.TestCase):
    @staticmethod
    def raw(mask, t=0, h=0, pressure=0):
        return struct.pack("<BBhHIH", mask, 0, t, h, pressure, 0)

    def test_decode_masks_ranges_and_unknown_bits(self):
        rec = b.decode_sensors_request(self.raw(7, 1234, 567, 101325))
        self.assertAlmostEqual(rec["t"], 12.34)
        self.assertAlmostEqual(rec["h"], 56.7)
        self.assertAlmostEqual(rec["p"], 1013.25)
        self.assertEqual(b.decode_sensors_request(self.raw(4, 9999, 9999, 30000)),
                         {"p": 300.0})
        self.assertEqual(b.decode_sensors_request(self.raw(1, -4000)), {"t": -40.0})
        self.assertEqual(b.decode_sensors_request(self.raw(1, 8000)), {"t": 80.0})
        self.assertEqual(b.decode_sensors_request(self.raw(2, h=0)), {"h": 0.0})
        self.assertEqual(b.decode_sensors_request(self.raw(2, h=1000)), {"h": 100.0})
        self.assertEqual(b.decode_sensors_request(self.raw(4, pressure=120000)),
                         {"p": 1200.0})
        for payload in (
            b"",
            self.raw(0),
            self.raw(8),
            self.raw(1, t=-4001),
            self.raw(1, t=8001),
            self.raw(2, h=1001),
            self.raw(4, pressure=29999),
            self.raw(4, pressure=120001),
        ):
            with self.assertRaises(ValueError, msg=payload.hex()):
                b.decode_sensors_request(payload)


class FakeBackend:
    def __init__(self):
        self.now = 1700000000.9
        self.time = types.SimpleNamespace(time=lambda: self.now)
        self.STARTED = self.now - 100.2
        self.__version__ = "4.9.9-dev"
        self.REBOOT_TOKEN = "secret"
        self.REBOOT_CMD = "reboot"
        self.SENSORS = {}
        self.speed_gate = None
        self.ookla_gate = None
        self.Speed = types.SimpleNamespace(running=False, task=None, done=False)
        self.Ookla = types.SimpleNamespace(running=False, task=None, done=False)
        self.NetState = types.SimpleNamespace(results=[], updated=0.0)
        self.summary = {"state": "unknown", "ok": 0, "total": 0, "age": None}
        self.host = {"uptime": 1234, "load": 0.25}
        self.refresh_results = None
        self.refresh_summary = None
        self.starts = {"speed": 0, "ookla": 0, "reboot": 0, "net_refresh": 0}
        self.sessions = []
        self.noted = []

    def note_client(self, request):
        self.noted.append(request.remote)

    def net_summary(self):
        return self.summary

    def host_info(self):
        return self.host

    async def net_refresh(self, session):
        self.starts["net_refresh"] += 1
        self.sessions.append(session)
        if self.refresh_results is not None:
            self.NetState.results = self.refresh_results
        if self.refresh_summary is not None:
            self.summary = self.refresh_summary
        self.NetState.updated = self.now

    def speed_state(self):
        return {
            "running": self.Speed.running, "done": self.Speed.done,
            "cur": 12.5, "avg": 45.5, "mb": 78.5, "sec": 1.5, "err": "",
        }

    async def speed_run(self, session):
        self.starts["speed"] += 1
        self.sessions.append(session)
        try:
            if self.speed_gate is not None:
                await self.speed_gate.wait()
        finally:
            self.Speed.running = False
            self.Speed.done = True

    def ookla_state(self):
        return {
            "running": self.Ookla.running, "done": self.Ookla.done,
            "phase": "ping" if self.Ookla.running else "",
            "progress": 0.5, "ping": 12.3, "jitter": 1.2, "dl": None,
            "ul": None, "loss": None, "server": "Srv", "isp": "ISP",
            "url": "https://example.test", "err": "",
        }

    async def ookla_run(self):
        self.starts["ookla"] += 1
        try:
            if self.ookla_gate is not None:
                await self.ookla_gate.wait()
        finally:
            self.Ookla.running = False
            self.Ookla.done = True

    def schedule_reboot(self):
        self.starts["reboot"] += 1


class EndpointTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.backend = FakeBackend()
        self.backend.speed_gate = asyncio.Event()
        self.backend.ookla_gate = asyncio.Event()
        app = web.Application()
        b.register_routes(app, self.backend)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()

    async def asyncTearDown(self):
        for gate in (self.backend.speed_gate, self.backend.ookla_gate):
            gate.set()
        for obj in (self.backend.Speed, self.backend.Ookla):
            if obj.task is not None:
                await asyncio.gather(obj.task, return_exceptions=True)
        await self.client.close()

    @staticmethod
    async def frames(response):
        raw = await response.read()
        return p.parse_response(raw)

    @staticmethod
    def sensor_frame(payload, *, seq=0, revision=0, last=True,
                     frame_type=p.FrameType.SENSORS_REQUEST):
        return p.pack_frame(frame_type, payload, seq=seq, revision=revision, last=last)

    async def test_status_endpoint(self):
        response = await self.client.get("/api/v2/status")
        self.assertEqual(response.status, 200)
        self.assertEqual(response.headers["Content-Type"], b.CONTENT_TYPE)
        self.assertIsNone(response.headers.get("Transfer-Encoding"))
        frames = await self.frames(response)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].frame_type, p.FrameType.STATUS)
        self.assertEqual(frames[0].payload,
                         b.encode_status("4.9.9-dev", 100))
        self.assertEqual(frames[0].revision, int(self.backend.now))

    async def test_net_endpoint_and_force_refresh(self):
        self.backend.NetState.results = [
            {"name": "Шлюз", "ok": True, "ms": 2, "err": ""},
            {"name": "DNS", "ok": False, "ms": None, "err": "таймаут"},
        ]
        self.backend.summary = {"state": "ok", "ok": 2, "total": 2, "age": 3}
        self.backend.NetState.updated = self.backend.now - 10
        response = await self.client.get("/api/v2/net")
        frames = await self.frames(response)
        self.assertEqual([f.frame_type for f in frames],
                         [p.FrameType.NET_INFO, p.FrameType.NET_CHECK,
                          p.FrameType.NET_CHECK])
        self.assertEqual(frames[0].payload, b.encode_net_info(
            self.backend.summary, self.backend.host))
        self.assertEqual(frames[1].payload, b.encode_net_check(
            0, 2, self.backend.NetState.results[0]))
        self.assertEqual(frames[2].payload, b.encode_net_check(
            1, 2, self.backend.NetState.results[1]))
        self.assertEqual(self.backend.starts["net_refresh"], 0)

        self.backend.refresh_results = [
            {"name": "Новый", "ok": True, "ms": 5, "err": ""},
        ]
        self.backend.refresh_summary = {"state": "partial", "ok": 1,
                                        "total": 1, "age": 0}
        response = await self.client.get("/api/v2/net?force=1")
        frames = await self.frames(response)
        self.assertEqual(self.backend.starts["net_refresh"], 1)
        self.assertEqual(self.backend.sessions[-1], None)
        self.assertEqual(len(frames), 2)
        self.assertEqual(frames[0].payload, b.encode_net_info(
            self.backend.refresh_summary, self.backend.host))
        self.assertEqual(frames[1].payload, b.encode_net_check(
            0, 1, self.backend.refresh_results[0]))

        response = await self.client.get("/api/v2/net?force=1")
        await response.read()
        self.assertEqual(self.backend.starts["net_refresh"], 1)

    async def test_speed_get_post_and_single_run(self):
        response = await self.client.get("/api/v2/speed")
        frames = await self.frames(response)
        self.assertEqual([f.frame_type for f in frames], [p.FrameType.SPEED])
        self.assertEqual(frames[0].payload,
                         b.encode_speed(self.backend.speed_state()))

        response = await self.client.post("/api/v2/speed")
        frames = await self.frames(response)
        self.assertEqual(struct.unpack_from("<B", frames[0].payload, 0)[0] & 1, 1)
        await asyncio.sleep(0)
        self.assertEqual(self.backend.starts["speed"], 1)
        response = await self.client.post("/api/v2/speed")
        await response.read()
        await asyncio.sleep(0)
        self.assertEqual(self.backend.starts["speed"], 1)
        self.backend.speed_gate.set()
        await asyncio.gather(self.backend.Speed.task)

    async def test_ookla_get_post_and_single_run(self):
        response = await self.client.get("/api/v2/ookla")
        frames = await self.frames(response)
        self.assertEqual([f.frame_type for f in frames], [p.FrameType.OOKLA])
        self.assertEqual(frames[0].payload,
                         b.encode_ookla(self.backend.ookla_state()))
        response = await self.client.post("/api/v2/ookla")
        await response.read()
        await asyncio.sleep(0)
        self.assertEqual(self.backend.starts["ookla"], 1)
        response = await self.client.post("/api/v2/ookla")
        await response.read()
        await asyncio.sleep(0)
        self.assertEqual(self.backend.starts["ookla"], 1)
        self.backend.ookla_gate.set()
        await asyncio.gather(self.backend.Ookla.task)

    async def test_sensors_post_all_and_partial(self):
        body = self.sensor_frame(struct.pack("<BBhHIH", 7, 0, 1234, 567, 101325, 0))
        response = await self.client.post("/api/v2/sensors", data=body)
        self.assertEqual(response.status, 200)
        frames = await self.frames(response)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].frame_type, p.FrameType.RESULT)
        self.assertEqual(p.unpack_value(frames[0].payload), (0, 0))
        self.assertTrue(frames[0].last)
        minute = int(self.backend.now // 60)
        self.assertEqual(self.backend.SENSORS[minute], {
            "t": 12.34, "h": 56.7, "p": 1013.25,
        })
        body = self.sensor_frame(struct.pack("<BBhHIH", 4, 0, 9999, 9999, 30000, 0))
        response = await self.client.post("/api/v2/sensors", data=body)
        self.assertEqual(response.status, 200)
        await response.read()
        self.assertEqual(self.backend.SENSORS[minute], {"p": 300.0})

    async def test_sensors_reject_bad_frames_and_bodies(self):
        good = struct.pack("<BBhHIH", 1, 0, 1234, 0, 0, 0)
        bad_bodies = [
            b"",
            b"{}",
            bytes(501),
            self.sensor_frame(good, seq=1),
            self.sensor_frame(good, revision=1),
            self.sensor_frame(good, last=False),
            self.sensor_frame(good, frame_type=p.FrameType.RESULT),
            self.sensor_frame(b""),
            self.sensor_frame(b"\x00" * 11),
            self.sensor_frame(b"\x00" * 12),
            self.sensor_frame(struct.pack("<BBhHIH", 1, 0, 8001, 0, 0, 0)),
        ]
        for index, body in enumerate(bad_bodies):
            response = await self.client.post("/api/v2/sensors", data=body)
            raw = await response.read()
            frame = p.parse_frame(raw)
            if len(body) > p.MAX_FRAME_SIZE:
                self.assertEqual(response.status, 413, index)
                self.assertEqual(p.unpack_value(frame.payload)[0],
                                 int(p.ErrorCode.TOO_LARGE))
            else:
                self.assertEqual(response.status, 400, index)
                self.assertEqual(frame.frame_type, p.FrameType.ERROR, index)
                self.assertEqual(p.unpack_value(frame.payload)[0],
                                 int(p.ErrorCode.BAD_REQUEST))
            self.assertEqual(int(response.headers["Content-Length"]), len(raw))
        self.assertEqual(self.backend.SENSORS, {})

    async def test_reboot_tokens_and_result(self):
        self.backend.REBOOT_TOKEN = ""
        response = await self.client.post("/api/v2/reboot", headers={"X-Token": "x"})
        frame = p.parse_frame(await response.read())
        self.assertEqual(response.status, 403)
        self.assertEqual(p.unpack_value(frame.payload)[0],
                         int(p.ErrorCode.DISABLED))

        self.backend.REBOOT_TOKEN = "secret"
        with self.assertLogs("clock", level="WARNING"):
            response = await self.client.post("/api/v2/reboot", headers={"X-Token": "bad"})
        frame = p.parse_frame(await response.read())
        self.assertEqual(response.status, 403)
        self.assertEqual(p.unpack_value(frame.payload)[0],
                         int(p.ErrorCode.BAD_TOKEN))
        self.assertEqual(self.backend.starts["reboot"], 0)

        with self.assertLogs("clock", level="WARNING"):
            response = await self.client.post("/api/v2/reboot", headers={"X-Token": "secret"})
        frames = await self.frames(response)
        self.assertEqual(response.status, 200)
        self.assertEqual(frames[0].frame_type, p.FrameType.RESULT)
        self.assertEqual(p.unpack_value(frames[0].payload), (0, 0))
        self.assertEqual(self.backend.starts["reboot"], 1)


if __name__ == "__main__":
    unittest.main()
