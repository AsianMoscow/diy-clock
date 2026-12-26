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
