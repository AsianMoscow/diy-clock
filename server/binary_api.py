# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Потоковые HTTP-ответы бинарного протокола /api/v2.

Ответ собирается по кадрам: известная длина вычисляется заранее, payload
создаётся по мере отправки, весь ответ в памяти не накапливается. Ошибка до
начала потока возвращается отдельным кадром ERROR с кодом HTTP; ошибка после
начала потока обрывает соединение, чтобы клиент не увидел ложный LAST.
"""
from __future__ import annotations

import logging
import struct
from functools import wraps
from typing import Callable

from aiohttp import web

import clock_protocol as proto
from clock_protocol import ErrorCode

log = logging.getLogger("clock")

CONTENT_TYPE = "application/vnd.diyclock.binary"
MAX_RESPONSE_BYTES = 1 << 20
MAX_FRAMES = 0x10000

ERROR_HTTP_STATUS = {
    ErrorCode.BAD_REQUEST: 400,
    ErrorCode.UNKNOWN_RESOURCE: 404,
    ErrorCode.NO_DATA: 404,
    ErrorCode.DISABLED: 403,
    ErrorCode.BAD_TOKEN: 403,
    ErrorCode.SOURCE_UNAVAILABLE: 503,
    ErrorCode.INTERNAL: 500,
    ErrorCode.TOO_LARGE: 413,
    ErrorCode.UNSUPPORTED_VERSION: 400,
}


class BinaryHttpError(Exception):
    """Ошибка запроса до начала потока: код станет кадром ERROR и HTTP-статусом."""

    def __init__(self, code: ErrorCode | int, detail: int = 0, message: str = ""):
        code = int(code)
        if code not in ERROR_HTTP_STATUS:
            raise ValueError(f"код ошибки недопустим для ERROR: {code}")
        if not 0 <= int(detail) <= 0xFFFF:
            raise ValueError("деталь ошибки вне u16")
        self.code = code
        self.detail = int(detail)
        self.status = ERROR_HTTP_STATUS[code]
        super().__init__(message or f"{ErrorCode(code).name} (detail={detail})")


class BinaryResponse:
    """Сборщик плана ответа: типы, длины и ленивые генераторы payload."""

    def __init__(self, revision: int = 0):
        revision = int(revision)
        if not 0 <= revision <= 0xFFFFFFFF:
            raise ValueError("ревизия вне u32")
        self.revision = revision
        self._slots: list[tuple[int, int, Callable[[], bytes]]] = []
        self._bytes = 0

    @property
    def frame_count(self) -> int:
        return len(self._slots)

    @property
    def content_length(self) -> int:
        return self._bytes

    def _append(self, frame_type: int, payload_len: int,
                producer: Callable[[], bytes]) -> "BinaryResponse":
        frame_type = int(frame_type)
        if frame_type not in proto.KNOWN_TYPES:
            raise ValueError(f"неизвестный тип кадра: {frame_type:#x}")
        if not 0 <= payload_len <= proto.MAX_PAYLOAD:
            raise ValueError(f"payload_len вне 0…{proto.MAX_PAYLOAD}")
        if not callable(producer):
            raise TypeError("генератор payload должен вызываться")
        if len(self._slots) + 1 > MAX_FRAMES:
            raise ValueError("слишком много кадров в ответе")
        added = proto.HEADER_SIZE + payload_len
        if self._bytes + added > MAX_RESPONSE_BYTES:
            raise ValueError("ответ больше предела MAX_RESPONSE_BYTES")
        self._slots.append((frame_type, payload_len, producer))
        self._bytes += added
        return self

    def add(self, frame_type: int, payload: bytes) -> "BinaryResponse":
        """Добавляет кадр с готовым payload (не больше 480 байт)."""
        if not isinstance(payload, (bytes, bytearray, memoryview)):
            raise TypeError("payload должен быть bytes")
        data = bytes(payload)
        if len(data) > proto.MAX_PAYLOAD:
            raise ValueError(f"payload больше {proto.MAX_PAYLOAD} байт")
        return self._append(frame_type, len(data), lambda data=data: data)

    def add_lazy(self, frame_type: int, payload_len: int,
                 producer: Callable[[], bytes]) -> "BinaryResponse":
        """Добавляет кадр, payload которого будет собран во время отправки."""
        payload_len = int(payload_len)
        return self._append(frame_type, payload_len, producer)

    def build(self) -> "BinaryPlan":
        if not self._slots:
            raise ValueError("пустой бинарный ответ")
        return BinaryPlan(self.revision, tuple(self._slots), self._bytes)


class BinaryPlan:
    """Проверенный неизменяемый план потокового ответа."""

    def __init__(self, revision: int,
                 slots: tuple[tuple[int, int, Callable[[], bytes]], ...],
                 content_length: int):
        self.revision = revision
        self._slots = slots
        self.content_length = content_length

    @property
    def frame_count(self) -> int:
        return len(self._slots)

    def iter_frames(self):
        """Лениво отдаёт готовые кадры; проверяет длину payload перед упаковкой."""
        last = len(self._slots) - 1
        for seq, (frame_type, payload_len, producer) in enumerate(self._slots):
            payload = producer()
            if not isinstance(payload, (bytes, bytearray, memoryview)):
                raise proto.FrameError("генератор payload вернул не bytes")
            payload = bytes(payload)
            if len(payload) != payload_len:
                raise proto.FrameError(
                    f"payload кадра {seq} длиной {len(payload)} вместо {payload_len}")
            yield proto.pack_frame(
                frame_type, payload, seq=seq, revision=self.revision,
                last=seq == last)


def binary_error_response(code: ErrorCode | int, detail: int = 0, *,
                          status: int | None = None) -> web.Response:
    """Ответ с одним кадром ERROR и той же известной длиной."""
    code = int(code)
    if code not in ERROR_HTTP_STATUS:
        raise ValueError(f"код ошибки недопустим для ERROR: {code}")
    if status is None:
        status = ERROR_HTTP_STATUS[code]
    frame = proto.pack_value(
        proto.FrameType.ERROR, code, detail, seq=0, revision=0, last=True)
    return web.Response(
        body=frame,
        status=status,
        content_type=CONTENT_TYPE,
        headers={"Cache-Control": "no-store"},
    )


def binary_endpoint(handler):
    """Превращает BinaryHttpError обработчика в HTTP-ошибку с кадром ERROR."""
    @wraps(handler)
    async def wrapped(request):
        try:
            return await handler(request)
        except BinaryHttpError as exc:
            return binary_error_response(exc.code, exc.detail)
    return wrapped


# ---------- Сводка состояния и прогноз (T-051, атом 3) ----------
CLOCK_PAYLOAD_SIZE = 336
FORECAST_PAYLOAD_SIZE = 152
ICON_CODES = {
    "unknown": 0, "sun": 1, "moon": 2, "cloud": 3,
    "fog": 4, "rain": 5, "snow": 6, "storm": 7,
}
NET_STATE_CODES = {"unknown": 0, "ok": 1, "partial": 2, "down": 3}
RATE_KEYS = ("usd", "eur", "cny", "eur_usd", "usd_cny")
COMMODITY_KEYS = ("brent", "wti", "gas", "heating")
CRYPTO_KEYS = ("btc", "eth", "sol", "ton")
LOSS_KEYS = ("personnel", "tanks", "apv", "artillery", "uav")
_QUOTE = struct.Struct("<BBiii")
_SECTION = struct.Struct("<BBi")
_HOUR = struct.Struct("<HhhBB")
assert (_SECTION.size, _QUOTE.size, _HOUR.size) == (6, 14, 8)


def _u8(value, default=0):
    try:
        return max(0, min(255, int(value)))
    except (TypeError, ValueError):
        return default


def _u32(value, default=0):
    try:
        return max(0, min(0xFFFFFFFF, int(value)))
    except (TypeError, ValueError):
        return default


def _i32(value, default=0):
    try:
        return max(-2147483648, min(2147483647, int(round(float(value)))))
    except (TypeError, ValueError):
        return default


def icon_code(name) -> int:
    if isinstance(name, int) and 0 <= name <= 7:
        return name
    return ICON_CODES.get(str(name or ""), 0)


def hhmm_minutes(value) -> int:
    """«06:58» -> минуты от полуночи; нет значения — NO_TIME_U16."""
    if isinstance(value, str):
        parts = value.strip().split(":")
        if len(parts) == 2:
            try:
                hour, minute = int(parts[0]), int(parts[1])
            except ValueError:
                return proto.NO_TIME_U16
            if 0 <= hour <= 23 and 0 <= minute <= 59:
                return hour * 60 + minute
    return proto.NO_TIME_U16


def _section(sec) -> tuple[bool, bool, int]:
    """Возвращает (ok, has, age) из ответа section(); возраст -1 при отсутствии."""
    if not isinstance(sec, dict):
        return False, False, -1
    has = sec.get("data") is not None
    ok = bool(sec.get("ok")) and has
    age = sec.get("age")
    return ok, has, -1 if age is None else _i32(age)


def _write_section_header(buf: bytearray, offset: int, sec, *,
                          low: bool = False) -> None:
    ok, has, age = _section(sec)
    flags = (1 if ok else 0) | (2 if has else 0) | (4 if low and has else 0)
    _SECTION.pack_into(buf, offset, flags, 0, age)


def _section_data(sec):
    if not isinstance(sec, dict):
        return None
    return sec.get("data")


def _write_quote(buf: bytearray, offset: int, quote) -> None:
    if not isinstance(quote, dict):
        return
    val = proto.sized_i32(quote.get("val"), 10000)
    chg = proto.sized_i32(quote.get("chg"), 100)
    pct = proto.sized_i32(quote.get("pct"), 100)
    _QUOTE.pack_into(buf, offset, 1, 0, val, chg, pct)


def _write_quotes(buf: bytearray, offset: int, sec, keys) -> None:
    data = _section_data(sec)
    if not isinstance(data, dict):
        return
    for i, key in enumerate(keys):
        _write_quote(buf, offset + i * _QUOTE.size, data.get(key))


def encode_clock(*, ts: int, balance: dict, weather: dict, rates: dict,
                 commodities: dict, crypto: dict, losses: dict, net: dict,
                 low_balance: float = 100) -> bytes:
    """Собирает payload CLOCK (336 байт) из ответов section() и net_summary()."""
    buf = bytearray(CLOCK_PAYLOAD_SIZE)
    struct.pack_into("<I", buf, 0, _u32(ts))
    net = net if isinstance(net, dict) else {}
    state = net.get("state")
    state_code = state if isinstance(state, int) and 0 <= state <= 3 else NET_STATE_CODES.get(str(state), 0)
    net_age = net.get("age")
    buf[4] = state_code
    buf[5] = _u8(net.get("ok"))
    buf[6] = _u8(net.get("total"))
    struct.pack_into("<i", buf, 8, -1 if net_age is None else _i32(net_age))

    # Баланс: заголовок 6 @12, val i32 @18, резерв @22..23.
    bdata = _section_data(balance)
    if isinstance(bdata, dict):
        bval, low = bdata.get("val"), bool(bdata.get("low"))
    else:
        bval = bdata
        try:
            low = bval is not None and float(bval) < float(low_balance)
        except (TypeError, ValueError):
            low = False
    _write_section_header(buf, 12, balance, low=low)
    if bval is not None:
        struct.pack_into("<i", buf, 18, proto.sized_i32(bval, 10000))

    # Погода: заголовок 6 @24, temp @30, icon @32, rise @34, set @36, desc @38.
    _write_section_header(buf, 24, weather)
    wdata = _section_data(weather)
    if isinstance(wdata, dict):
        struct.pack_into("<h", buf, 30, proto.sized_i16(wdata.get("temp")))
        buf[32] = icon_code(wdata.get("icon"))
        struct.pack_into("<H", buf, 34, hhmm_minutes(wdata.get("rise")))
        struct.pack_into("<H", buf, 36, hhmm_minutes(wdata.get("set")))
        buf[38:86] = proto.fit_utf8_bytes(str(wdata.get("desc") or ""), 48)

    # Курсы @86, товары @162, крипта @224.
    _write_section_header(buf, 86, rates)
    _write_quotes(buf, 92, rates, RATE_KEYS)
    _write_section_header(buf, 162, commodities)
    _write_quotes(buf, 168, commodities, COMMODITY_KEYS)
    _write_section_header(buf, 224, crypto)
    _write_quotes(buf, 230, crypto, CRYPTO_KEYS)

    # Потери @286: day @292, пары total/inc @296..335.
    _write_section_header(buf, 286, losses)
    ldata = _section_data(losses)
    if isinstance(ldata, dict):
        struct.pack_into("<i", buf, 292, _i32(ldata.get("day")))
        for i, key in enumerate(LOSS_KEYS):
            pair = ldata.get(key)
            pair = pair if isinstance(pair, dict) else {}
            struct.pack_into("<ii", buf, 296 + i * 8,
                             _i32(pair.get("total")), _i32(pair.get("inc")))
    assert len(buf) == CLOCK_PAYLOAD_SIZE
    return bytes(buf)


def encode_forecast(data: dict) -> bytes:
    """Собирает payload FORECAST (152 байта) из data секции weather."""
    data = data if isinstance(data, dict) else {}
    buf = bytearray(FORECAST_PAYLOAD_SIZE)
    fields = (
        (0, "temp", 1), (2, "feels", 1), (4, "hum", 1), (6, "tmax", 1),
        (8, "tmin", 1), (10, "pop", 1), (12, "press", 1),
        (14, "wind", 10), (16, "gust", 10), (18, "uv", 10), (20, "psum", 10),
    )
    for offset, key, scale in fields:
        struct.pack_into("<h", buf, offset, proto.sized_i16(data.get(key), scale))
    struct.pack_into("<I", buf, 22, _u32(data.get("daylen")))
    buf[26] = icon_code(data.get("icon"))
    raw_hours = data.get("hours")
    raw_hours = raw_hours if isinstance(raw_hours, list) else []
    hours = raw_hours[:8]
    buf[27] = len(hours)
    buf[28:36] = proto.fit_utf8_bytes(str(data.get("wdir") or ""), 8)
    buf[36:84] = proto.fit_utf8_bytes(str(data.get("desc") or ""), 48)
    struct.pack_into("<H", buf, 84, hhmm_minutes(data.get("rise")))
    struct.pack_into("<H", buf, 86, hhmm_minutes(data.get("set")))
    for i, hour in enumerate(hours):
        hour = hour if isinstance(hour, dict) else {}
        _HOUR.pack_into(
            buf, 88 + i * _HOUR.size,
            hhmm_minutes(hour.get("h")),
            proto.sized_i16(hour.get("t")),
            proto.sized_i16(hour.get("p")),
            icon_code(hour.get("i")),
            0,
        )
    assert len(buf) == FORECAST_PAYLOAD_SIZE
    return bytes(buf)


def register_routes(app: web.Application, backend) -> None:
    """Регистрирует реализованные бинарные маршруты /api/v2 для бэкенда (модуля server)."""

    @binary_endpoint
    async def clock_v2(request):
        backend.note_client(request)
        ts = _u32(backend.time.time())
        payload = encode_clock(
            ts=ts,
            balance=backend.section("balance"),
            weather=backend.section("weather"),
            rates=backend.section("rates"),
            commodities=backend.section("commodities"),
            crypto=backend.section("crypto"),
            losses=backend.section("losses"),
            net=backend.net_summary(),
            low_balance=backend.LOW_BALANCE,
        )
        plan = BinaryResponse(ts).add(proto.FrameType.CLOCK, payload).build()
        return await stream_binary(request, plan)

    @binary_endpoint
    async def forecast_v2(request):
        backend.note_client(request)
        sec = backend.section("weather")
        data = _section_data(sec)
        if not isinstance(data, dict):
            raise BinaryHttpError(ErrorCode.NO_DATA)
        payload = encode_forecast(data)
        age = sec.get("age") if isinstance(sec, dict) else None
        ts = _u32(backend.time.time())
        revision = _u32(ts - age) if age is not None else ts
        plan = BinaryResponse(revision).add(proto.FrameType.FORECAST, payload).build()
        return await stream_binary(request, plan)

    app.router.add_get("/api/v2/clock", clock_v2)
    app.router.add_get("/api/v2/forecast", forecast_v2)


async def stream_binary(request: web.Request, plan: BinaryPlan) -> web.StreamResponse:
    """Отправляет план потоково с Content-Length и без chunked.

    Первый кадр готовится до отправки заголовков: его ошибка ещё может стать
    HTTP-ошибкой. Сбой после начала потока закрывает соединение без LAST.
    """
    frames = plan.iter_frames()
    try:
        first = next(frames)
    except StopIteration:
        return binary_error_response(ErrorCode.INTERNAL)
    except Exception as exc:
        log.warning("бинарный ответ: ошибка до потока: %s", exc)
        return binary_error_response(ErrorCode.INTERNAL)

    response = web.StreamResponse(status=200, headers={
        "Content-Type": CONTENT_TYPE,
        "Content-Length": str(plan.content_length),
        "Cache-Control": "no-store",
    })
    await response.prepare(request)
    try:
        await response.write(first)
        for frame in frames:
            await response.write(frame)
    except Exception as exc:
        log.warning("бинарный ответ оборван: %s", exc)
        transport = request.transport
        if transport is not None:
            transport.close()
        return response
    await response.write_eof()
    return response
