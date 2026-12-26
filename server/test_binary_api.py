"""Потоковые HTTP-ответы /api/v2: известная длина, ленивость, обрывы и ошибки."""
import unittest

import aiohttp
from aiohttp import web
from aiohttp.test_utils import TestClient, TestServer

import binary_api as b
import clock_protocol as p


class PlanTests(unittest.TestCase):
    def test_plan_length_and_lazy_payloads(self):
        calls = []

        def second():
            calls.append("second")
            return b"xy"

        builder = b.BinaryResponse(revision=7)
        self.assertEqual(builder.content_length, 0)
        builder.add(p.FrameType.CLOCK, b"a")
        builder.add_lazy(p.FrameType.RESULT, 2, second)
        self.assertEqual(calls, [])
        plan = builder.build()
        self.assertEqual(plan.frame_count, 2)
        self.assertEqual(plan.content_length,
                         (p.HEADER_SIZE + 1) + (p.HEADER_SIZE + 2))

        frames = plan.iter_frames()
        first = p.parse_frame(next(frames))
        self.assertEqual(first.frame_type, p.FrameType.CLOCK)
        self.assertEqual(first.payload, b"a")
        self.assertFalse(first.last)
        self.assertEqual(calls, [])

        second_frame = p.parse_frame(next(frames))
        self.assertEqual(calls, ["second"])
        self.assertEqual(second_frame.payload, b"xy")
        self.assertTrue(second_frame.last)
        self.assertEqual(second_frame.seq, 1)
        self.assertEqual(second_frame.revision, 7)
        with self.assertRaises(StopIteration):
            next(frames)

    def test_plan_validation_and_limits(self):
        with self.assertRaises(ValueError):
            b.BinaryResponse(revision=-1)
        with self.assertRaises(ValueError):
            b.BinaryResponse().build()
        with self.assertRaises(ValueError):
            b.BinaryResponse().add(0x7F, b"")
        with self.assertRaises(ValueError):
            b.BinaryResponse().add(p.FrameType.RESULT, bytes(p.MAX_PAYLOAD + 1))
        with self.assertRaises(ValueError):
            b.BinaryResponse().add_lazy(p.FrameType.RESULT, p.MAX_PAYLOAD + 1, lambda: b"")
        with self.assertRaises(TypeError):
            b.BinaryResponse().add(p.FrameType.RESULT, "text")
        with self.assertRaises(TypeError):
            b.BinaryResponse().add_lazy(p.FrameType.RESULT, 1, b"not callable")

        builder = b.BinaryResponse()
        full = bytes(p.MAX_PAYLOAD)
        pairs = b.MAX_RESPONSE_BYTES // (p.HEADER_SIZE + p.MAX_PAYLOAD)
        for _ in range(pairs):
            builder.add(p.FrameType.BLOB_CHUNK, full)
        self.assertLessEqual(builder.content_length, b.MAX_RESPONSE_BYTES)
        with self.assertRaises(ValueError):
            builder.add(p.FrameType.BLOB_CHUNK, full)

    def test_payload_length_mismatch_fails_before_yield(self):
        plan = b.BinaryResponse().add_lazy(
            p.FrameType.RESULT, 2, lambda: b"x").build()
        with self.assertRaises(p.FrameError):
            next(plan.iter_frames())

    def test_error_response_codes_and_statuses(self):
        for code, status in b.ERROR_HTTP_STATUS.items():
            response = b.binary_error_response(code, 5)
            self.assertEqual(response.status, status)
            self.assertEqual(response.content_type, b.CONTENT_TYPE)
            frame = p.parse_frame(response.body)
            self.assertEqual(frame.frame_type, p.FrameType.ERROR)
            self.assertEqual(p.unpack_value(frame.payload), (int(code), 5))
            self.assertEqual((frame.seq, frame.revision), (0, 0))
            self.assertTrue(frame.last)
            self.assertEqual(response.content_length, len(response.body))
        with self.assertRaises(ValueError):
            b.binary_error_response(0)
        with self.assertRaises(ValueError):
            b.binary_error_response(p.ErrorCode.BAD_REQUEST, 0x10000)
        with self.assertRaises(ValueError):
            b.BinaryHttpError(p.ErrorCode.OK)


class HttpTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        app = web.Application()
        app.router.add_get("/ok", self.ok)
        app.router.add_get("/error", self.error)
        app.router.add_get("/raised", b.binary_endpoint(self.raised))
        app.router.add_get("/first-fails", self.first_fails)
        app.router.add_get("/broken", self.broken)
        self.client = TestClient(TestServer(app))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()

    @staticmethod
    async def ok(request):
        plan = (b.BinaryResponse(revision=42)
                .add(p.FrameType.CLOCK, b"hello")
                .add_lazy(p.FrameType.RESULT, 4, lambda: b"done")
                .build())
        return await b.stream_binary(request, plan)

    @staticmethod
    async def error(request):
        return b.binary_error_response(p.ErrorCode.NO_DATA, 3)

    @staticmethod
    async def raised(request):
        raise b.BinaryHttpError(p.ErrorCode.BAD_TOKEN, 9)

    @staticmethod
    async def first_fails(request):
        def fail():
            raise RuntimeError("нет данных")
        plan = b.BinaryResponse().add_lazy(
            p.FrameType.NET_INFO, 16, fail).build()
        return await b.stream_binary(request, plan)

    @staticmethod
    async def broken(request):
        def fail():
            raise RuntimeError("обрыв")

        plan = (b.BinaryResponse()
                .add(p.FrameType.RESULT, b"ok")
                .add_lazy(p.FrameType.STATUS, 8, fail)
                .build())
        return await b.stream_binary(request, plan)

    async def test_stream_has_known_length_without_chunked(self):
        response = await self.client.get("/ok")
        self.assertEqual(response.status, 200)
        self.assertEqual(response.headers["Content-Type"], b.CONTENT_TYPE)
        self.assertIsNone(response.headers.get("Transfer-Encoding"))
        expected = (
            p.pack_frame(p.FrameType.CLOCK, b"hello", seq=0, revision=42)
            + p.pack_frame(p.FrameType.RESULT, b"done", seq=1, revision=42, last=True)
        )
        self.assertEqual(int(response.headers["Content-Length"]), len(expected))
        raw = await response.read()
        self.assertEqual(raw, expected)
        frames = p.parse_response(raw)
        self.assertEqual([f.frame_type for f in frames],
                         [p.FrameType.CLOCK, p.FrameType.RESULT])
        self.assertFalse(frames[0].last)
        self.assertTrue(frames[1].last)

    async def test_error_before_stream(self):
        response = await self.client.get("/error")
        self.assertEqual(response.status, 404)
        self.assertEqual(response.headers["Content-Type"], b.CONTENT_TYPE)
        self.assertIsNone(response.headers.get("Transfer-Encoding"))
        raw = await response.read()
        self.assertEqual(int(response.headers["Content-Length"]), len(raw))
        frame = p.parse_frame(raw)
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual(p.unpack_value(frame.payload), (int(p.ErrorCode.NO_DATA), 3))
        self.assertTrue(frame.last)

    async def test_decorator_turns_error_into_frame(self):
        response = await self.client.get("/raised")
        self.assertEqual(response.status, 403)
        raw = await response.read()
        frame = p.parse_frame(raw)
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual(p.unpack_value(frame.payload),
                         (int(p.ErrorCode.BAD_TOKEN), 9))

    async def test_failure_of_first_frame_is_http_error(self):
        with self.assertLogs("clock", level="WARNING"):
            response = await self.client.get("/first-fails")
        self.assertEqual(response.status, 500)
        raw = await response.read()
        frame = p.parse_frame(raw)
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual(p.unpack_value(frame.payload),
                         (int(p.ErrorCode.INTERNAL), 0))
        self.assertTrue(frame.last)

    async def test_failure_inside_stream_has_no_last_frame(self):
        with self.assertLogs("clock", level="WARNING"):
            response = await self.client.get("/broken")
            self.assertEqual(response.status, 200)
            with self.assertRaises(aiohttp.ClientPayloadError):
                await response.read()


if __name__ == "__main__":
    unittest.main()
