# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Бинарный протокол DIY-часов: кадры, CRC и разбиение UTF-8.

Формат описан в ai-agents/BINARY_API.md. Модуль не зависит от aiohttp и
пригоден для сервера, тестов и эталонных проверок прошивки.
"""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass
from enum import IntEnum

MAGIC = b"DCLK"
VERSION = 1
HEADER_SIZE = 20
MAX_PAYLOAD = 480
MAX_FRAME_SIZE = HEADER_SIZE + MAX_PAYLOAD
FLAG_LAST = 0x0001
NO_VAL_I16 = -32768
NO_VALUE_I32 = -2147483648
NO_TIME_U16 = 0xFFFF


class FrameType(IntEnum):
    ERROR = 0x01
    RESULT = 0x02
    CLOCK = 0x10
    FORECAST = 0x20
    HISTORY_META = 0x30
    HISTORY_POINTS = 0x31
    BLOB_CHUNK = 0x32
    WEEK = 0x40
    QUOTE_META = 0x50
    NET_INFO = 0x70
    NET_CHECK = 0x71
    SPEED = 0x72
    OOKLA = 0x73
    STATUS = 0x80
    SENSORS_REQUEST = 0x90


KNOWN_TYPES = frozenset(int(t) for t in FrameType)


class ErrorCode(IntEnum):
    OK = 0
    BAD_REQUEST = 1
    UNKNOWN_RESOURCE = 2
    NO_DATA = 3
    DISABLED = 4
    BAD_TOKEN = 5
    SOURCE_UNAVAILABLE = 6
    INTERNAL = 7
    TOO_LARGE = 8
    UNSUPPORTED_VERSION = 9


class FrameError(ValueError):
    """Кадр повреждён или нарушает контракт протокола."""


# magic, version, type, flags, seq, revision, payload_len
_HEADER = struct.Struct("<4sBBHHIH")
_CRC = struct.Struct("<I")
_FULL_HEADER = struct.Struct("<4sBBHHIHI")
_VALUE = struct.Struct("<HH")

assert _HEADER.size == 16 and _FULL_HEADER.size == HEADER_SIZE


@dataclass(frozen=True)
class Frame:
    frame_type: int
    flags: int
    seq: int
    revision: int
    payload: bytes

    @property
    def last(self) -> bool:
        return bool(self.flags & FLAG_LAST)


def pack_frame(frame_type: int, payload: bytes, *, seq: int = 0,
               revision: int = 0, last: bool = False) -> bytes:
    """Собирает один кадр с CRC32 по первым 16 байтам заголовка и payload."""
    if not isinstance(payload, (bytes, bytearray, memoryview)):
        raise TypeError("payload должен быть bytes")
    payload = bytes(payload)
    frame_type = int(frame_type)
    if frame_type not in KNOWN_TYPES:
        raise FrameError(f"неизвестный тип кадра: {frame_type:#x}")
    if not 0 <= seq <= 0xFFFF:
        raise FrameError("номер кадра вне u16")
    if not 0 <= revision <= 0xFFFFFFFF:
        raise FrameError("ревизия вне u32")
    if len(payload) > MAX_PAYLOAD:
        raise FrameError(f"payload больше {MAX_PAYLOAD} байт")
    flags = FLAG_LAST if last else 0
    prefix = _HEADER.pack(MAGIC, VERSION, frame_type, flags, seq, revision, len(payload))
    crc = zlib.crc32(prefix)
    crc = zlib.crc32(payload, crc) & 0xFFFFFFFF
    return prefix + _CRC.pack(crc) + payload


def value_payload(code: int, detail: int = 0) -> bytes:
    """Payload ERROR/RESULT: code u16 и detail u16."""
    if not 0 <= int(code) <= 0xFFFF or not 0 <= int(detail) <= 0xFFFF:
        raise FrameError("код результата вне u16")
    return _VALUE.pack(int(code), int(detail))


def pack_value(frame_type: int, code: int, detail: int = 0, **kwargs) -> bytes:
    """ERROR или RESULT с числовым кодом и деталью."""
    return pack_frame(frame_type, value_payload(code, detail), **kwargs)


def unpack_value(payload: bytes) -> tuple[int, int]:
    if len(payload) != _VALUE.size:
        raise FrameError("неверная длина ERROR/RESULT")
    return _VALUE.unpack(payload)


def parse_frame(data: bytes) -> Frame:
    """Проверяет ровно один кадр: длину, сигнатуру, версию, флаги и CRC."""
    if len(data) < HEADER_SIZE:
        raise FrameError("кадр короче заголовка")
    magic, version, frame_type, flags, seq, revision, payload_len, crc = _FULL_HEADER.unpack_from(data)
    if magic != MAGIC:
        raise FrameError("неверная сигнатура")
    if version != VERSION:
        raise FrameError(f"неподдерживаемая версия: {version}")
    if flags & ~FLAG_LAST:
        raise FrameError("неизвестные флаги кадра")
    if frame_type not in KNOWN_TYPES:
        raise FrameError(f"неизвестный тип кадра: {frame_type:#x}")
    if payload_len > MAX_PAYLOAD:
        raise FrameError("payload больше предела")
    expected = HEADER_SIZE + payload_len
    if len(data) != expected:
        raise FrameError(f"длина кадра {len(data)} вместо {expected}")
    payload = bytes(data[HEADER_SIZE:])
    calc = zlib.crc32(data[:16])
    calc = zlib.crc32(payload, calc) & 0xFFFFFFFF
    if crc != calc:
        raise FrameError("неверная CRC")
    return Frame(frame_type, flags, seq, revision, payload)


def parse_response(data: bytes, *, require_last: bool = True) -> list[Frame]:
    """Разбирает поток кадров одного ответа и проверяет порядок/ревизию."""
    frames: list[Frame] = []
    offset = 0
    revision = None
    while offset < len(data):
        if len(data) - offset < HEADER_SIZE:
            raise FrameError("неполный заголовок кадра")
        payload_len = struct.unpack_from("<H", data, offset + 14)[0]
        if payload_len > MAX_PAYLOAD:
            raise FrameError("payload больше предела")
        size = HEADER_SIZE + payload_len
        if offset + size > len(data):
            raise FrameError("кадр оборван")
        frame = parse_frame(data[offset:offset + size])
        if frame.seq != len(frames):
            raise FrameError(f"нарушена последовательность: {frame.seq} вместо {len(frames)}")
        if revision is None:
            revision = frame.revision
        elif frame.revision != revision:
            raise FrameError("ревизия изменилась внутри ответа")
        if frame.last and offset + size != len(data):
            raise FrameError("флаг LAST не на последнем кадре")
        frames.append(frame)
        offset += size
    if not frames:
        raise FrameError("пустой ответ")
    if require_last and not frames[-1].last:
        raise FrameError("нет последнего кадра")
    return frames


def split_utf8_bytes(text: str, max_bytes: int) -> list[bytes]:
    """Режет UTF-8 на куски не длиннее max_bytes, не разрывая символ."""
    if max_bytes < 4:
        raise ValueError("max_bytes меньше максимального символа UTF-8")
    raw = text.encode("utf-8")
    chunks: list[bytes] = []
    start = 0
    while start < len(raw):
        end = min(start + max_bytes, len(raw))
        while end < len(raw) and (raw[end] & 0xC0) == 0x80:
            end -= 1
        if end <= start:
            raise ValueError("невозможно нарезать UTF-8 без разрыва символа")
        chunks.append(raw[start:end])
        start = end
    return chunks


def fit_utf8_bytes(text: str, max_bytes: int) -> bytes:
    """Обрезает строку по границе символа и дополняет NUL до max_bytes."""
    if max_bytes < 1:
        raise ValueError("max_bytes должен быть положительным")
    raw = text.encode("utf-8")
    if len(raw) >= max_bytes:
        end = max_bytes - 1
        while end > 0 and (raw[end] & 0xC0) == 0x80:
            end -= 1
        raw = raw[:end]
    return raw + b"\0" * (max_bytes - len(raw))


def truncate_utf8_bytes(text: str, max_bytes: int) -> bytes:
    """UTF-8 без NUL не длиннее max_bytes, обрезка только по границе символа."""
    if max_bytes < 0:
        raise ValueError("max_bytes не может быть отрицательным")
    raw = text.encode("utf-8")
    if len(raw) <= max_bytes:
        return raw
    end = max_bytes
    while end > 0 and (raw[end] & 0xC0) == 0x80:
        end -= 1
    return raw[:end]


def sized_i16(value, scale: int = 1, *, missing: int = NO_VAL_I16) -> int:
    """Число в i16 с масштабом; None становится признаком отсутствия."""
    if value is None:
        return missing
    scaled = int(round(float(value) * scale))
    return max(-32767, min(32767, scaled))


def sized_i32(value, scale: int = 1, *, missing: int = NO_VALUE_I32) -> int:
    """Число в i32 с масштабом; None становится признаком отсутствия."""
    if value is None:
        return missing
    scaled = int(round(float(value) * scale))
    return max(-2147483647, min(2147483647, scaled))
