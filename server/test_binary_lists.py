"""История, неделя, цитата и факты дня: точные кадры, фрагменты UTF-8 и маршруты."""
import json
import os
import struct
import tempfile
import types
import unittest
from unittest.mock import patch

from aiohttp import web
from aiohttp.test_utils import TestClient, TestServer

import binary_api as b
import clock_protocol as p

os.environ.setdefault("BILL_LOGIN", "test")
os.environ.setdefault("BILL_PASSWORD", "test")


class FakeBackend:
    def __init__(self):
        self.now = 1700000000.9
        self.time = types.SimpleNamespace(time=lambda: self.now)
        self.noted = []
        self.history_calls = []
        self.quotes = [
            {"text": "Короткая цитата", "author": "Автор"},
            {
                "text": "Цитата 🌍 с переносом\n" * 40,
                "author": "А" * 100,
            },
        ]
        self.week = [
            {"date": f"2026-12-{20 + i:02d}",
             "n": 1000 + i, "t": 1.5 + i, "i": "rain" if i % 2 else "sun"}
            for i in range(7)
        ]
        self.day_payload = {
            "sections": [
                {"t": "Этот день в истории",
                 "items": ["1961 — Событие 🌍 " + "слово " * 120,
                           "Другое событие\nс переносом"]},
                {"t": "Родились", "items": ["1800 — Кто-то"]},
            ],
        }
        self.day_error = None

    def note_client(self, request):
        self.noted.append(request.remote)

    def load_quotes(self):
        return self.quotes

    def history_series(self, start, step, points, fields):
        self.history_calls.append((start, step, points, list(fields)))
        out = {}
        for name in fields:
            if name == "t":
                out[name] = [None if i % 5 == 0 else i * 0.1 for i in range(points)]
            elif name == "p":
                out[name] = [750.0 + i * 0.1 for i in range(points)]
            else:
                out[name] = [50.0 + i * 0.1 for i in range(points)]
        return out

    def week_rows(self):
        return self.week

    async def day_get(self, session, month, day):
        if self.day_error:
            raise self.day_error
        return self.day_payload


class HistoryPayloadTests(unittest.TestCase):
    def test_meta_and_points_exact(self):
        meta = b.encode_history_meta(1700000000, 1800, 48, ["t", "p"])
        self.assertEqual(meta, struct.pack("<IIHBB", 1700000000, 1800, 48, 0b101, 0))
        payload = b.encode_history_points(
            1, 2, ["t", "p"],
            {"t": [10.1, None, -5.0], "p": [750.0, 751.2, None]},
        )
        self.assertEqual(payload[:4], struct.pack("<HH", 1, 2))
        self.assertEqual(
            payload[4:],
            struct.pack("<hhhh", p.NO_VAL_I16, 7512, -50, p.NO_VAL_I16),
        )
        three = b.encode_history_points(
            0, 1, ["t", "h", "p"], {"t": [12.34], "h": [65.6], "p": [745.67]},
        )
        self.assertEqual(three[4:], struct.pack("<hhh", 123, 656, 7457))
        with self.assertRaises(ValueError):
            b.encode_history_meta(1, 1, 1, [])
        with self.assertRaises(ValueError):
            b.encode_history_meta(1, 1, 1, ["x"])
        with self.assertRaises(ValueError):
            b.encode_history_meta(1, 1, 70000, ["t"])
        with self.assertRaises(ValueError):
            b.encode_history_points(0, 200, ["t", "h", "p"], {})


class WeekPayloadTests(unittest.TestCase):
    def test_exact_week(self):
        rows = [
            {"date": "2026-12-20", "n": 1200, "t": -3.4, "i": "snow"},
            {"date": "2026-12-21", "n": 0, "t": 0, "i": "sun"},
            {"date": "2026-12-22", "n": 99999, "t": 12.9, "i": "cloud"},
            {"date": "2026-12-23", "n": "bad", "t": None},
            {"date": "2026-12-24", "n": -5, "t": 5, "i": "нет"},
            {"date": "2026-12-25", "n": 5, "t": 6, "i": "fog"},
            {"date": "2026-12-26", "n": 7, "t": 7, "i": "storm"},
        ]
        payload = b.encode_week(rows)
        self.assertEqual(len(payload), b.WEEK_PAYLOAD_SIZE)
        self.assertEqual(payload[:2], b"\x07\x00")
        self.assertEqual(
            struct.unpack_from("<HBBihBB", payload, 2),
            (2026, 12, 20, 1200, -3, 6, 0),
        )
        self.assertEqual(
            struct.unpack_from("<HBBihBB", payload, 2 + 3 * 12),
            (2026, 12, 23, -1, p.NO_VAL_I16, 0, 0),
        )
        self.assertEqual(
            struct.unpack_from("<HBBihBB", payload, 2 + 4 * 12)[3:6],
            (-1, 5, 0),
        )
        with self.assertRaises(ValueError):
            b.encode_week(rows[:6])
        with self.assertRaises(ValueError):
            b.encode_week(rows[:6] + [{"date": "плохо"}])


class EndpointTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.backend = FakeBackend()
        app = web.Application()
        b.register_routes(app, self.backend)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()

    async def test_history_frames_and_parameters(self):
        response = await self.client.get(
            "/api/v2/history?hours=24&points=48&fields=t,p")
        self.assertEqual(response.status, 200)
        self.assertEqual(response.headers["Content-Type"], b.CONTENT_TYPE)
        self.assertIsNone(response.headers.get("Transfer-Encoding"))
        raw = await response.read()
        self.assertEqual(int(response.headers["Content-Length"]), len(raw))
        frames = p.parse_response(raw)
        self.assertEqual([f.frame_type for f in frames],
                         [p.FrameType.HISTORY_META, p.FrameType.HISTORY_POINTS])
        end = (int(self.backend.now // 60) + 1) * 60
        self.assertEqual(struct.unpack("<IIHBB", frames[0].payload),
                         (end, 30 * 60, 48, 0b101, 0))
        self.assertEqual(frames[0].revision, end)
        self.assertEqual(frames[1].revision, end)
        self.assertTrue(frames[1].last)
        start, count = struct.unpack_from("<HH", frames[1].payload, 0)
        self.assertEqual((start, count), (0, 48))
        self.assertEqual(
            struct.unpack_from("<hh", frames[1].payload, 4),
            (p.NO_VAL_I16, 7500),
        )
        self.assertEqual(self.backend.history_calls[-1][1:],
                         (30, 48, ["t", "p"]))

    async def test_history_large_chunking_three_fields(self):
        response = await self.client.get(
            "/api/v2/history?hours=168&points=288&fields=p,t,h")
        self.assertEqual(response.status, 200)
        frames = p.parse_response(await response.read())
        meta = struct.unpack("<IIHBB", frames[0].payload)
        self.assertEqual(meta, ((int(self.backend.now // 60) + 1) * 60,
                                168 * 60 // 288 * 60, 288, 0b111, 0))
        points_frames = frames[1:]
        self.assertEqual(len(points_frames), 4)
        starts = [struct.unpack_from("<HH", f.payload, 0) for f in points_frames]
        self.assertEqual(starts, [(0, 79), (79, 79), (158, 79), (237, 51)])
        for frame in frames:
            self.assertLessEqual(len(frame.payload), p.MAX_PAYLOAD)
            self.assertEqual(frame.revision, frames[0].revision)
        self.assertTrue(frames[-1].last)
        self.assertFalse(any(f.last for f in frames[:-1]))

    async def test_history_default_and_bad_queries(self):
        response = await self.client.get("/api/v2/history")
        frames = p.parse_response(await response.read())
        self.assertEqual(struct.unpack("<IIHBB", frames[0].payload)[2:],
                         (144, 0b101, 0))
        for query in ("hours=0", "hours=721", "hours=x",
                      "points=11", "points=289", "fields=", "fields=x",
                      "fields=t,x"):
            response = await self.client.get(f"/api/v2/history?{query}")
            self.assertEqual(response.status, 400, query)
            frame = p.parse_frame(await response.read())
            self.assertEqual(frame.frame_type, p.FrameType.ERROR)
            self.assertEqual(p.unpack_value(frame.payload)[0],
                             int(p.ErrorCode.BAD_REQUEST))

    async def test_week_endpoint(self):
        response = await self.client.get("/api/v2/week")
        self.assertEqual(response.status, 200)
        frames = p.parse_response(await response.read())
        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertEqual(frame.frame_type, p.FrameType.WEEK)
        self.assertEqual(frame.payload, b.encode_week(self.backend.week))
        self.assertEqual(frame.revision, 1700000000)
        self.assertTrue(frame.last)

    async def test_quote_chunks_author_and_random(self):
        response = await self.client.get("/api/v2/quote?i=1")
        self.assertEqual(response.status, 200)
        raw = await response.read()
        frames = p.parse_response(raw)
        meta = frames[0]
        self.assertEqual(meta.frame_type, p.FrameType.QUOTE_META)
        count, index, text_len, author_len, pad = struct.unpack_from(
            "<IIHBB", meta.payload, 0)
        self.assertEqual((count, index, pad), (2, 1, 0))
        author = meta.payload[12:]
        self.assertEqual(len(author), author_len)
        self.assertLessEqual(author_len, 79)
        self.assertEqual(author.decode("utf-8"), "А" * 39)
        text_raw = self.backend.quotes[1]["text"].encode("utf-8")
        self.assertEqual(text_len, len(text_raw))
        blobs = frames[1:]
        self.assertGreater(len(blobs), 1)
        joined = b""
        offset = 0
        for frame in blobs:
            self.assertEqual(frame.frame_type, p.FrameType.BLOB_CHUNK)
            start, total, length = struct.unpack_from("<HHH", frame.payload, 0)
            self.assertEqual((start, total), (offset, len(text_raw)))
            chunk = frame.payload[6:]
            self.assertEqual(len(chunk), length)
            chunk.decode("utf-8")
            joined += chunk
            offset += length
        self.assertEqual(joined, text_raw)
        self.assertEqual(offset, len(text_raw))
        self.assertTrue(frames[-1].last)
        self.assertFalse(any(f.last for f in frames[:-1]))

        with patch.object(b.random, "randrange", return_value=1):
            response = await self.client.get("/api/v2/quote?random=1")
            frames = p.parse_response(await response.read())
        self.assertEqual(struct.unpack_from("<II", frames[0].payload, 0), (2, 1))

    async def test_quote_empty(self):
        self.backend.quotes = []
        response = await self.client.get("/api/v2/quote?i=5")
        frames = p.parse_response(await response.read())
        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertEqual(frame.frame_type, p.FrameType.QUOTE_META)
        self.assertEqual(frame.payload,
                         struct.pack("<IIHBB", 0, 0, 0, 0, 0))
        self.assertTrue(frame.last)

    async def test_day_chunks_utf8_and_errors(self):
        response = await self.client.get("/api/v2/day?m=12&d=26")
        self.assertEqual(response.status, 200)
        frames = p.parse_response(await response.read())
        self.assertTrue(all(f.frame_type == p.FrameType.BLOB_CHUNK for f in frames))
        expected = b.day_text(self.backend.day_payload).encode("utf-8")
        self.assertGreater(len(result := b"".join(f.payload[6:] for f in frames)),
                           b.BLOB_CHUNK_MAX)
        self.assertEqual(result, expected)
        total = len(expected)
        offset = 0
        for frame in frames:
            start, t, length = struct.unpack_from("<HHH", frame.payload, 0)
            self.assertEqual((start, t), (offset, total))
            chunk = frame.payload[6:]
            self.assertEqual(len(chunk), length)
            chunk.decode("utf-8")
            offset += length
        self.assertEqual(offset, total)
        self.assertTrue(frames[-1].last)

        for path in ("/api/v2/day", "/api/v2/day?m=0&d=1",
                     "/api/v2/day?m=13&d=1", "/api/v2/day?m=x&d=1"):
            response = await self.client.get(path)
            self.assertEqual(response.status, 400, path)
            frame = p.parse_frame(await response.read())
            self.assertEqual(p.unpack_value(frame.payload)[0],
                             int(p.ErrorCode.BAD_REQUEST))

        self.backend.day_error = RuntimeError("Википедия недоступна")
        response = await self.client.get("/api/v2/day?m=12&d=26")
        self.assertEqual(response.status, 503)
        frame = p.parse_frame(await response.read())
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual(p.unpack_value(frame.payload)[0],
                         int(p.ErrorCode.SOURCE_UNAVAILABLE))
        self.backend.day_error = None
        self.backend.day_payload = {"err": "Нет связи", "sections": []}
        response = await self.client.get("/api/v2/day?m=12&d=26")
        self.assertEqual(response.status, 503)


class ServerIntegrationTests(unittest.TestCase):
    def test_server_week_rows_reads_cache(self):
        import server
        import week
        days = week.dates()
        cache = {days[-1]: {"n": 123, "t": 4.2, "i": "rain"}}
        with tempfile.NamedTemporaryFile("w", encoding="utf-8",
                                         suffix=".json", delete=False) as f:
            json.dump(cache, f)
            path = f.name
        try:
            with patch.object(server, "WEEK_FILE", path):
                rows = server.week_rows()
        finally:
            os.unlink(path)
        self.assertEqual(len(rows), 7)
        self.assertEqual([r["date"] for r in rows], days)
        self.assertEqual(rows[-1], {"date": days[-1], "n": 123,
                                    "t": 4.2, "i": "rain"})
        self.assertEqual(rows[0]["date"], days[0])

    def test_server_registers_list_routes(self):
        import server
        paths = {r.resource.canonical for r in server.app.router.routes() if r.resource}
        for path in ("/api/v2/history", "/api/v2/week",
                     "/api/v2/quote", "/api/v2/day"):
            self.assertIn(path, paths)


if __name__ == "__main__":
    unittest.main()
