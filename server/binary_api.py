# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Потоковые HTTP-ответы бинарного протокола /api/v2.

Ответ собирается по кадрам: известная длина вычисляется заранее, payload
создаётся по мере отправки, весь ответ в памяти не накапливается. Ошибка до
начала потока возвращается отдельным кадром ERROR с кодом HTTP; ошибка после
начала потока обрывает соединение, чтобы клиент не увидел ложный LAST.
"""
from __future__ import annotations

import asyncio
import hmac
import logging
import random
import struct
import subprocess
from datetime import date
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


# ---------- История, неделя, цитата и факты дня (T-051, атом 4) ----------
HISTORY_META_SIZE = 12
WEEK_PAYLOAD_SIZE = 86
BLOB_CHUNK_MAX = 474
HISTORY_FIELDS = ("t", "h", "p")
HISTORY_FIELD_MASK = {"t": 1, "h": 2, "p": 4}
_HISTORY_META = struct.Struct("<IIHBB")
_HISTORY_HEAD = struct.Struct("<HH")
_I16 = struct.Struct("<h")
_WEEK_DAY = struct.Struct("<HBBihBB")
_BLOB = struct.Struct("<HHH")
_QUOTE_META = struct.Struct("<IIHBB")
assert (_HISTORY_META.size, _WEEK_DAY.size, _BLOB.size,
        _QUOTE_META.size) == (12, 12, 6, 12)


def encode_history_meta(end: int, step: int, points: int, fields) -> bytes:
    """HISTORY_META: конец периода, шаг и маска полей в каноническом порядке."""
    fields = list(fields)
    if not fields:
        raise ValueError("нужно хотя бы одно поле истории")
    mask = 0
    for name in fields:
        if name not in HISTORY_FIELD_MASK:
            raise ValueError(f"неизвестное поле истории: {name}")
        mask |= HISTORY_FIELD_MASK[name]
    if not 0 <= int(points) <= 0xFFFF:
        raise ValueError("points вне u16")
    buf = bytearray(HISTORY_META_SIZE)
    _HISTORY_META.pack_into(buf, 0, _u32(end), _u32(step), int(points), mask, 0)
    return bytes(buf)


def encode_history_points(start_index: int, count: int, fields,
                          series: dict) -> bytes:
    """HISTORY_POINTS: count точек начиная с start_index, поля в порядке t,h,p."""
    fields = list(fields)
    if not fields or any(f not in HISTORY_FIELD_MASK for f in fields):
        raise ValueError("недопустимые поля истории")
    if not 0 <= int(start_index) <= 0xFFFF or not 0 <= int(count) <= 0xFFFF:
        raise ValueError("диапазон точек вне u16")
    start_index, count = int(start_index), int(count)
    size = _HISTORY_HEAD.size + count * len(fields) * _I16.size
    if size > proto.MAX_PAYLOAD:
        raise ValueError("payload HISTORY_POINTS больше предела")
    buf = bytearray(size)
    _HISTORY_HEAD.pack_into(buf, 0, start_index, count)
    offset = _HISTORY_HEAD.size
    for index in range(start_index, start_index + count):
        for name in fields:
            values = series.get(name) if isinstance(series, dict) else None
            value = None
            if isinstance(values, (list, tuple)) and index < len(values):
                value = values[index]
            _I16.pack_into(buf, offset, proto.sized_i16(value, 10))
            offset += _I16.size
    return bytes(buf)


def encode_week(rows) -> bytes:
    """WEEK: семь дней от старого к новому; count=-1 и NO_VAL_I16 при отсутствии."""
    if not isinstance(rows, (list, tuple)) or len(rows) != 7:
        raise ValueError("неделя должна содержать ровно 7 дней")
    buf = bytearray(WEEK_PAYLOAD_SIZE)
    buf[0] = 7
    for i, row in enumerate(rows):
        if not isinstance(row, dict):
            raise ValueError("день недели должен быть объектом")
        day = date.fromisoformat(str(row.get("date", "")))
        count = row.get("n")
        if isinstance(count, bool) or not isinstance(count, int) or not 0 <= count <= 99999:
            count = -1
        _WEEK_DAY.pack_into(
            buf, 2 + i * _WEEK_DAY.size,
            day.year, day.month, day.day, count,
            proto.sized_i16(row.get("t")), icon_code(row.get("i")), 0,
        )
    return bytes(buf)


def encode_quote_meta(count: int, index: int, text_len: int, author) -> bytes:
    """QUOTE_META: счётчик/номер, длина текста и автор UTF-8 (до 79 байт)."""
    if not 0 <= int(text_len) <= 0xFFFF:
        raise ValueError("text_len вне u16")
    author_raw = proto.truncate_utf8_bytes(str(author or ""), 79)
    return _QUOTE_META.pack(
        _u32(count), _u32(index), int(text_len), len(author_raw), 0,
    ) + author_raw


def day_text(p: dict) -> str:
    """Текст фактов дня: «# Раздел» и пункты по строкам."""
    if not isinstance(p, dict):
        return ""
    if p.get("err") and not p.get("sections"):
        return "!" + str(p["err"]) + "\n"
    out = []
    for sec in p.get("sections", []) or []:
        if not isinstance(sec, dict):
            continue
        out.append("# " + str(sec.get("t", "")))
        out += [str(i).replace("\n", " ") for i in sec.get("items", []) or []]
    return "\n".join(out) + "\n"


def _utf8_chunk_ranges(raw: bytes, max_bytes: int):
    if max_bytes < 4:
        raise ValueError("max_bytes меньше максимального символа UTF-8")
    ranges = []
    start = 0
    while start < len(raw):
        end = min(start + max_bytes, len(raw))
        while end < len(raw) and (raw[end] & 0xC0) == 0x80:
            end -= 1
        if end <= start:
            raise ValueError("невозможно нарезать UTF-8 без разрыва символа")
        ranges.append((start, end))
        start = end
    return ranges


def _plan_blob(response: BinaryResponse, raw: bytes) -> None:
    """Добавляет ленивые BLOB_CHUNK-кадры для готовых UTF-8 байт (до 65535)."""
    if len(raw) > 0xFFFF:
        raise ValueError("BLOB больше 65535 байт")
    total = len(raw)
    for start, end in _utf8_chunk_ranges(raw, BLOB_CHUNK_MAX):
        length = end - start
        response.add_lazy(
            proto.FrameType.BLOB_CHUNK, _BLOB.size + length,
            lambda start=start, end=end, length=length, total=total, raw=raw:
                _BLOB.pack(start, total, length) + raw[start:end],
        )


def _query_int(request: web.Request, name: str, default: int, lo: int, hi: int) -> int:
    raw = request.query.get(name)
    if raw is None:
        return default
    try:
        value = int(raw)
    except (TypeError, ValueError):
        raise ValueError(name) from None
    if not lo <= value <= hi:
        raise ValueError(name)
    return value


def _parse_history_fields(raw) -> list[str]:
    if raw is None:
        return ["t", "p"]
    tokens = [token.strip() for token in str(raw).split(",")]
    if not tokens or any(token not in HISTORY_FIELDS for token in tokens):
        raise ValueError("fields")
    return [name for name in HISTORY_FIELDS if name in set(tokens)]


# ---------- Сеть, скорость, состояние и действия (T-051, атом 5) ----------
NET_INFO_SIZE = 16
NET_CHECK_HEAD_SIZE = 8
NET_CHECK_MAX = 8
SPEED_BASE_SIZE = 20
OOKLA_BASE_SIZE = 32
STATUS_BASE_SIZE = 8
SENSORS_REQUEST_SIZE = 12
OOKLA_PHASE_CODES = {
    "": 0, "start": 1, "ping": 2, "download": 3, "upload": 4, "done": 5,
}
_NET_INFO = struct.Struct("<BBBBiii")
_NET_CHECK = struct.Struct("<BBBBhBB")
_SPEED_HEAD = struct.Struct("<BBiiiiBB")
_OOKLA_HEAD = struct.Struct("<BBHiiiiiHHBBBB")
_STATUS = struct.Struct("<BBBBI")
_SENSORS = struct.Struct("<BBhHIH")
assert (_NET_INFO.size, _NET_CHECK.size, _SPEED_HEAD.size, _OOKLA_HEAD.size,
        _STATUS.size, _SENSORS.size) == (16, 8, 20, 32, 8, 12)


def _state_code(value) -> int:
    if isinstance(value, int) and not isinstance(value, bool) and 0 <= value <= 3:
        return value
    return NET_STATE_CODES.get(str(value or ""), 0)


def encode_net_info(summary, host) -> bytes:
    """NET_INFO (16 байт): итог проверки сети и аптайм/нагрузка хоста."""
    summary = summary if isinstance(summary, dict) else {}
    host = host if isinstance(host, dict) else {}
    age = summary.get("age")
    uptime = host.get("uptime")
    load = host.get("load")
    buf = bytearray(NET_INFO_SIZE)
    _NET_INFO.pack_into(
        buf, 0,
        _state_code(summary.get("state")),
        _u8(summary.get("ok")),
        _u8(summary.get("total")),
        0,
        proto.sized_i32(age, 1, missing=-1),
        proto.sized_i32(uptime, 1, missing=-1),
        proto.sized_i32(load, 100, missing=-1),
    )
    return bytes(buf)


def encode_net_check(index: int, count: int, check) -> bytes:
    """NET_CHECK: одна контрольная точка; строки обрезаются по UTF-8."""
    index, count = int(index), int(count)
    if not 1 <= count <= NET_CHECK_MAX or not 0 <= index < count:
        raise ValueError("недопустимый номер/количество точек сети")
    check = check if isinstance(check, dict) else {}
    name = proto.truncate_utf8_bytes(str(check.get("name") or ""), 39)
    err = proto.truncate_utf8_bytes(str(check.get("err") or ""), 31)
    raw_ms = check.get("ms")
    has_ms = (isinstance(raw_ms, (int, float)) and not isinstance(raw_ms, bool))
    ms = proto.sized_i16(raw_ms) if has_ms else proto.NO_VAL_I16
    flags = (1 if check.get("ok") else 0) | (2 if has_ms else 0)
    head = _NET_CHECK.pack(index, count, flags, len(name), ms, len(err), 0)
    return head + bytes(name) + bytes(err)


def encode_speed(state) -> bytes:
    """SPEED: состояние быстрого теста скорости, скорости в *10."""
    state = state if isinstance(state, dict) else {}
    flags = (1 if state.get("running") else 0) | (2 if state.get("done") else 0)
    err = proto.truncate_utf8_bytes(str(state.get("err") or ""), 79)
    head = _SPEED_HEAD.pack(
        flags, 0,
        proto.sized_i32(state.get("cur"), 10),
        proto.sized_i32(state.get("avg"), 10),
        proto.sized_i32(state.get("mb"), 10),
        proto.sized_i32(state.get("sec"), 10),
        len(err), 0,
    )
    return head + bytes(err)


def _ookla_phase(value) -> int:
    if isinstance(value, int) and not isinstance(value, bool) and 0 <= value <= 5:
        return value
    return OOKLA_PHASE_CODES.get(str(value or ""), 0)


def _progress_u16(value) -> int:
    try:
        return max(0, min(10000, int(round(float(value) * 10000))))
    except (TypeError, ValueError):
        return 0


def encode_ookla(state) -> bytes:
    """OOKLA: состояние теста Ookla; пять величин *10, прогресс 0…10000."""
    state = state if isinstance(state, dict) else {}
    flags = (1 if state.get("running") else 0) | (2 if state.get("done") else 0)
    server = proto.truncate_utf8_bytes(str(state.get("server") or ""), 63)
    isp = proto.truncate_utf8_bytes(str(state.get("isp") or ""), 47)
    err = proto.truncate_utf8_bytes(str(state.get("err") or ""), 79)
    head = _OOKLA_HEAD.pack(
        flags, _ookla_phase(state.get("phase")), 0,
        proto.sized_i32(state.get("ping"), 10),
        proto.sized_i32(state.get("jitter"), 10),
        proto.sized_i32(state.get("dl"), 10),
        proto.sized_i32(state.get("ul"), 10),
        proto.sized_i32(state.get("loss"), 10),
        _progress_u16(state.get("progress")), 0,
        len(server), len(isp), len(err), 0,
    )
    return head + bytes(server) + bytes(isp) + bytes(err)


def encode_status(version, uptime: int) -> bytes:
    """STATUS: версия сервера (до 63 байт UTF-8) и аптайм."""
    raw = proto.truncate_utf8_bytes(str(version or ""), 63)
    return _STATUS.pack(1, 0, len(raw), 0, _u32(uptime)) + bytes(raw)


def decode_sensors_request(payload: bytes) -> dict:
    """Проверяет payload SENSORS_REQUEST и возвращает показания в единицах датчиков."""
    if not isinstance(payload, (bytes, bytearray, memoryview)) or len(payload) != SENSORS_REQUEST_SIZE:
        raise ValueError("неверная длина SENSORS_REQUEST")
    mask, _pad, t_raw, h_raw, p_raw, _pad2 = _SENSORS.unpack(payload)
    if not mask or mask & ~0x07:
        raise ValueError("недопустимая маска датчиков")
    rec = {}
    if mask & 1:
        if not -4000 <= t_raw <= 8000:
            raise ValueError("температура вне диапазона")
        rec["t"] = t_raw / 100.0
    if mask & 2:
        if not 0 <= h_raw <= 1000:
            raise ValueError("влажность вне диапазона")
        rec["h"] = h_raw / 10.0
    if mask & 4:
        if not 30000 <= p_raw <= 120000:
            raise ValueError("давление вне диапазона")
        rec["p"] = p_raw / 100.0
    return rec


async def _read_body_limited(request: web.Request, limit: int) -> bytes:
    """Читает тело не больше limit байт; превышение — TOO_LARGE (413)."""
    chunks = []
    total = 0
    while True:
        chunk = await request.content.read(min(4096, limit + 1 - total))
        if not chunk:
            break
        total += len(chunk)
        if total > limit:
            raise BinaryHttpError(ErrorCode.TOO_LARGE)
        chunks.append(chunk)
    return b"".join(chunks)


def _result_plan() -> "BinaryPlan":
    return BinaryResponse(0).add(
        proto.FrameType.RESULT,
        proto.value_payload(ErrorCode.OK, 0),
    ).build()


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

    @binary_endpoint
    async def history_v2(request):
        backend.note_client(request)
        try:
            hours = _query_int(request, "hours", 24, 1, 720)
            points = _query_int(request, "points", 144, 12, 288)
            fields = _parse_history_fields(request.query.get("fields"))
        except ValueError:
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        step_min = max(1, hours * 60 // points)
        now_min = int(backend.time.time() // 60) + 1
        start_min = now_min - step_min * points
        end_sec = now_min * 60
        step_sec = step_min * 60
        try:
            series = backend.history_series(start_min, step_min, points, fields)
        except Exception as exc:
            log.warning("история: ошибка получения: %s", exc)
            raise BinaryHttpError(ErrorCode.INTERNAL)
        if not isinstance(series, dict):
            raise BinaryHttpError(ErrorCode.INTERNAL)
        record_bytes = 2 * len(fields)
        per_frame = max(1, (proto.MAX_PAYLOAD - _HISTORY_HEAD.size) // record_bytes)
        response = BinaryResponse(_u32(end_sec)).add(
            proto.FrameType.HISTORY_META,
            encode_history_meta(end_sec, step_sec, points, fields),
        )
        for start in range(0, points, per_frame):
            count = min(per_frame, points - start)
            response.add_lazy(
                proto.FrameType.HISTORY_POINTS,
                _HISTORY_HEAD.size + count * record_bytes,
                lambda start=start, count=count:
                    encode_history_points(start, count, fields, series),
            )
        return await stream_binary(request, response.build())

    @binary_endpoint
    async def week_v2(request):
        backend.note_client(request)
        try:
            rows = backend.week_rows()
        except Exception as exc:
            log.warning("неделя: ошибка данных: %s", exc)
            raise BinaryHttpError(ErrorCode.INTERNAL)
        try:
            payload = encode_week(rows)
        except (TypeError, ValueError) as exc:
            log.warning("неделя: неверные данные: %s", exc)
            raise BinaryHttpError(ErrorCode.INTERNAL)
        plan = BinaryResponse(_u32(backend.time.time())).add(
            proto.FrameType.WEEK, payload).build()
        return await stream_binary(request, plan)

    @binary_endpoint
    async def quote_v2(request):
        backend.note_client(request)
        items = backend.load_quotes()
        items = items if isinstance(items, list) else []
        if not items:
            count = index = 0
            text = author = ""
        else:
            if request.query.get("random"):
                index = random.randrange(len(items))
            else:
                try:
                    index = int(request.query.get("i", "0")) % len(items)
                except (TypeError, ValueError):
                    index = 0
            quote = items[index] if isinstance(items[index], dict) else {}
            text = str(quote.get("text") or "")
            author = str(quote.get("author") or "")
            count = len(items)
        raw_text = proto.truncate_utf8_bytes(text, 0xFFFF)
        response = BinaryResponse(_u32(backend.time.time())).add(
            proto.FrameType.QUOTE_META,
            encode_quote_meta(count, index, len(raw_text), author),
        )
        _plan_blob(response, raw_text)
        return await stream_binary(request, response.build())

    @binary_endpoint
    async def day_v2(request):
        backend.note_client(request)
        try:
            month = int(request.query["m"])
            day = int(request.query["d"])
        except (KeyError, TypeError, ValueError):
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        if not (1 <= month <= 12 and 1 <= day <= 31):
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        try:
            payload = await backend.day_get(request.app.get("session"), month, day)
        except Exception as exc:
            log.warning("факты дня %02d-%02d: %s", month, day, exc)
            raise BinaryHttpError(ErrorCode.SOURCE_UNAVAILABLE)
        if not isinstance(payload, dict) or (payload.get("err") and not payload.get("sections")):
            raise BinaryHttpError(ErrorCode.SOURCE_UNAVAILABLE)
        raw_text = proto.truncate_utf8_bytes(day_text(payload), 0xFFFF)
        response = BinaryResponse(_u32(backend.time.time()))
        _plan_blob(response, raw_text)
        if response.frame_count == 0:
            response.add(proto.FrameType.BLOB_CHUNK, _BLOB.pack(0, 0, 0))
        return await stream_binary(request, response.build())

    @binary_endpoint
    async def net_v2(request):
        backend.note_client(request)
        now = backend.time.time()
        if request.query.get("force") == "1" and now - backend.NetState.updated > 5:
            await backend.net_refresh(request.app.get("session"))
            now = backend.time.time()
        summary = backend.net_summary()
        host = backend.host_info()
        response = BinaryResponse(_u32(now)).add(
            proto.FrameType.NET_INFO, encode_net_info(summary, host))
        results = backend.NetState.results
        checks = list(results)[:NET_CHECK_MAX] if isinstance(results, (list, tuple)) else []
        for index, check in enumerate(checks):
            payload = encode_net_check(index, len(checks), check)
            response.add(proto.FrameType.NET_CHECK, payload)
        return await stream_binary(request, response.build())

    @binary_endpoint
    async def speed_v2(request):
        backend.note_client(request)
        if request.method == "POST" and not backend.Speed.running:
            backend.Speed.running = True
            backend.Speed.task = asyncio.create_task(
                backend.speed_run(request.app.get("session")))
        plan = BinaryResponse(_u32(backend.time.time())).add(
            proto.FrameType.SPEED, encode_speed(backend.speed_state())).build()
        return await stream_binary(request, plan)

    @binary_endpoint
    async def ookla_v2(request):
        backend.note_client(request)
        if request.method == "POST" and not backend.Ookla.running:
            backend.Ookla.running = True
            backend.Ookla.task = asyncio.create_task(backend.ookla_run())
        plan = BinaryResponse(_u32(backend.time.time())).add(
            proto.FrameType.OOKLA, encode_ookla(backend.ookla_state())).build()
        return await stream_binary(request, plan)

    @binary_endpoint
    async def status_v2(request):
        now = backend.time.time()
        payload = encode_status(backend.__version__, max(0, int(now - backend.STARTED)))
        plan = BinaryResponse(_u32(now)).add(proto.FrameType.STATUS, payload).build()
        return await stream_binary(request, plan)

    @binary_endpoint
    async def sensors_v2(request):
        backend.note_client(request)
        body = await _read_body_limited(request, proto.MAX_FRAME_SIZE)
        try:
            frame = proto.parse_frame(body)
        except proto.FrameError:
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        if (frame.frame_type != proto.FrameType.SENSORS_REQUEST or frame.seq != 0
                or frame.revision != 0 or not frame.last):
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        try:
            rec = decode_sensors_request(frame.payload)
        except ValueError:
            raise BinaryHttpError(ErrorCode.BAD_REQUEST)
        backend.SENSORS[int(backend.time.time() // 60)] = rec
        return await stream_binary(request, _result_plan())

    @binary_endpoint
    async def reboot_v2(request):
        backend.note_client(request)
        token = backend.REBOOT_TOKEN
        if not token:
            raise BinaryHttpError(ErrorCode.DISABLED)
        supplied = request.headers.get("X-Token", "").encode("utf-8", "replace")
        if not hmac.compare_digest(supplied, token.encode("utf-8")):
            log.warning("перезагрузка: неверный токен от %s", request.remote)
            raise BinaryHttpError(ErrorCode.BAD_TOKEN)
        log.warning("перезагрузка роутера по запросу %s (%s)", request.remote,
                    request.headers.get("User-Agent", "?"))
        backend.schedule_reboot()
        return await stream_binary(request, _result_plan())

    app.router.add_get("/api/v2/clock", clock_v2)
    app.router.add_get("/api/v2/forecast", forecast_v2)
    app.router.add_get("/api/v2/history", history_v2)
    app.router.add_get("/api/v2/week", week_v2)
    app.router.add_get("/api/v2/quote", quote_v2)
    app.router.add_get("/api/v2/day", day_v2)
    app.router.add_get("/api/v2/net", net_v2)
    app.router.add_get("/api/v2/speed", speed_v2)
    app.router.add_post("/api/v2/speed", speed_v2)
    app.router.add_get("/api/v2/ookla", ookla_v2)
    app.router.add_post("/api/v2/ookla", ookla_v2)
    app.router.add_get("/api/v2/status", status_v2)
    app.router.add_post("/api/v2/sensors", sensors_v2)
    app.router.add_post("/api/v2/reboot", reboot_v2)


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
