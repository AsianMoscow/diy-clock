# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Приёмник GitHub webhook и раздача OTA-сборок для DIY-часов.

Слушает 127.0.0.1:8099; снаружи доступен только через Caddy на домене часов:
  POST /hooks/dev         — webhook GitHub (push в dev или main): проверка
                            X-Hub-Signature-256, запуск deploy/build-firmware.sh <ветка>
                            в фоне (одна сборка за раз; push во время сборки ждёт очереди).
  POST /hooks/main        — псевдоним того же webhook для новых настроек GitHub.
                            dev собирается только, main собирается и публикуется для OTA.
  GET  /ota/latest        — {sha, version, size} последней сборки (нужен X-OTA-Token).
  GET  /ota/firmware.bin  — прошивка (нужен X-OTA-Token).
  GET  /ota/espota.py     — скрипт espota для RPi (нужен X-OTA-Token).
  GET  /ota/health        — состояние без токена (для отладки, без секретов).

Секреты (вне git, chmod 600):
  HOOK_SECRET_FILE=/etc/diy-clock/webhook.secret — секрет webhook GitHub
  OTA_TOKEN_FILE=/etc/diy-clock/ota.token        — токен для RPi
"""
import asyncio
import hashlib
import hmac
import json
import os
import subprocess
import time

from aiohttp import web

SECRET_FILE = os.environ.get("HOOK_SECRET_FILE", "/etc/diy-clock/webhook.secret")
TOKEN_FILE = os.environ.get("OTA_TOKEN_FILE", "/etc/diy-clock/ota.token")
BUILD_SCRIPT = os.environ.get(
    "BUILD_SCRIPT",
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "build-firmware.sh"),
)
FW_DIR = os.environ.get("CLOCK_FW_DIR", "/var/lib/diy-clock/firmware")
LOG_FILE = os.environ.get("HOOK_LOG", "/var/lib/diy-clock/hook.log")
HOST = os.environ.get("HOOK_HOST", "127.0.0.1")
PORT = int(os.environ.get("HOOK_PORT", "8099"))
BRANCHES = {
    "refs/heads/dev": "dev",
    "refs/heads/main": "main",
}
SKIP_MARK = "[skip build]"
BUILD_TIMEOUT = 900


def read_text(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


def log(msg):
    line = f"{time.strftime('%Y-%m-%d %H:%M:%S')} {msg}"
    print(line, flush=True)
    try:
        with open(LOG_FILE, "a", encoding="utf-8") as f:
            f.write(line + "\n")
    except OSError:
        pass


class Builder:
    def __init__(self):
        self.task = None
        self.pending = []
        self.last_error = ""
        self.last_branch = ""

    @property
    def running(self):
        return bool(self.task and not self.task.done())

    def trigger(self, reason, branch):
        if self.running:
            self.pending = [p for p in self.pending if p[0] != branch]
            self.pending.append((branch, reason))
            log(f"сборка {branch} уже в очереди: запомнил ещё один запуск ({reason})")
            return
        self.task = asyncio.create_task(self.run(branch, reason))

    async def run(self, branch, reason):
        while True:
            self.last_branch = branch
            log(f"сборка {branch}: старт ({reason})")
            rc = await asyncio.to_thread(self._build, branch)
            self.last_error = "" if rc == 0 else f"build {branch} exit {rc}"
            log(f"сборка {branch}: " + ("готово" if rc == 0 else
                f"ошибка (код {rc}), см. hook.log и BUILD.md"))
            if not self.pending:
                break
            branch, reason = self.pending.pop(0)

    def _build(self, branch):
        try:
            with open(LOG_FILE, "a", encoding="utf-8") as out:
                p = subprocess.run([BUILD_SCRIPT, branch], stdout=out, stderr=subprocess.STDOUT,
                                   timeout=BUILD_TIMEOUT)
            return p.returncode
        except Exception as e:  # noqa: BLE001
            log(f"сборка {branch}: исключение {e!r}")
            return 1


builder = Builder()


def token_ok(request):
    want = read_text(TOKEN_FILE)
    got = request.headers.get("X-OTA-Token", "")
    return bool(want) and hmac.compare_digest(got.encode("utf-8"), want.encode("utf-8"))


async def hook_handler(request):
    secret = read_text(SECRET_FILE)
    if not secret:
        return web.json_response({"ok": False, "err": "no secret"}, status=500)
    body = await request.read()
    sig = request.headers.get("X-Hub-Signature-256", "")
    expect = "sha256=" + hmac.new(secret.encode("utf-8"), body, hashlib.sha256).hexdigest()
    if not hmac.compare_digest(sig.encode("utf-8"), expect.encode("utf-8")):
        log(f"webhook: неверная подпись от {request.remote}")
        return web.json_response({"ok": False, "err": "bad signature"}, status=403)
    event = request.headers.get("X-GitHub-Event", "")
    if event == "ping":
        return web.json_response({"ok": True, "pong": True})
    if event != "push":
        return web.json_response({"ok": True, "ignored": event})
    try:
        data = json.loads(body or b"{}")
    except ValueError:
        return web.json_response({"ok": False, "err": "bad json"}, status=400)
    ref = data.get("ref")
    branch = BRANCHES.get(ref)
    if not branch:
        log(f"webhook: push в {ref} — игнорирую")
        return web.json_response({"ok": True, "ignored": ref})
    message = ((data.get("head_commit") or {}).get("message") or "")
    if SKIP_MARK in message:
        log(f"webhook: служебный коммит в {branch} ({SKIP_MARK}) — пропускаю")
        return web.json_response({"ok": True, "ignored": "skip"})
    after = str(data.get("after", ""))[:12]
    mode = "сборка и OTA" if branch == "main" else "только сборка"
    log(f"webhook: push в {branch} ({after}), {mode}")
    builder.trigger(f"push {after}", branch)
    return web.json_response({"ok": True, "building": True, "branch": branch})


async def latest_handler(request):
    if not token_ok(request):
        return web.json_response({"ok": False, "err": "forbidden"}, status=403)
    sha = read_text(os.path.join(FW_DIR, "sha"))
    path = os.path.join(FW_DIR, "firmware.bin")
    if not sha or not os.path.isfile(path):
        return web.json_response({"ok": False, "err": "no build"}, status=404)
    return web.json_response({
        "sha": sha,
        "version": read_text(os.path.join(FW_DIR, "version")),
        "size": os.path.getsize(path),
        "building": builder.running,
    })


def send_file(request, name, ctype):
    if not token_ok(request):
        return web.json_response({"ok": False, "err": "forbidden"}, status=403)
    path = os.path.join(FW_DIR, name)
    if not os.path.isfile(path):
        return web.json_response({"ok": False, "err": "not found"}, status=404)
    return web.FileResponse(path, headers={"Content-Type": ctype, "Cache-Control": "no-store"})


async def health_handler(request):
    return web.json_response({
        "ok": True,
        "building": builder.running,
        "branch": builder.last_branch,
        "sha": read_text(os.path.join(FW_DIR, "sha")),
        "version": read_text(os.path.join(FW_DIR, "version")),
        "last_error": builder.last_error,
    })


app = web.Application()
app.router.add_post("/hooks/dev", hook_handler)
app.router.add_post("/hooks/main", hook_handler)
app.router.add_get("/ota/latest", latest_handler)
app.router.add_get("/ota/firmware.bin", lambda r: send_file(r, "firmware.bin", "application/octet-stream"))
app.router.add_get("/ota/espota.py", lambda r: send_file(r, "espota.py", "text/x-python"))
app.router.add_get("/ota/health", health_handler)

if __name__ == "__main__":
    log(f"hook server on http://{HOST}:{PORT}")
    web.run_app(app, host=HOST, port=PORT, print=None)
