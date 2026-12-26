"""Хранилище данных RPi: общий каталог, атомарная запись и один писатель недели."""
import asyncio
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

os.environ.setdefault("BILL_LOGIN", "test")
os.environ.setdefault("BILL_PASSWORD", "test")

import pi_server
import server
import week


class DataDirTests(unittest.TestCase):
    def test_data_dir_sets_all_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            env = os.environ.copy()
            env.update({
                "BILL_LOGIN": "test",
                "BILL_PASSWORD": "test",
                "DATA_DIR": tmp,
                "PYTHONPATH": str(Path(server.__file__).resolve().parent),
            })
            for name in ("SOURCES_CACHE", "QUOTES_FILE", "FACTS_DIR", "WEEK_FILE",
                         "HISTORY_FILE"):
                env.pop(name, None)
            code = ("import json, server; print(json.dumps({k: getattr(server, k) for k in "
                    "('DATA_DIR','SOURCES_CACHE','QUOTES_FILE','FACTS_DIR','WEEK_FILE',"
                    "'HISTORY_FILE')}, ensure_ascii=False))")
            result = subprocess.run([sys.executable, "-c", code], env=env,
                                    capture_output=True, text=True, check=True)
            paths = json.loads(result.stdout.strip().splitlines()[-1])
            self.assertEqual(paths["DATA_DIR"], tmp)
            self.assertEqual(paths["SOURCES_CACHE"], os.path.join(tmp, "sources_cache.json"))
            self.assertEqual(paths["QUOTES_FILE"], os.path.join(tmp, "quotes.txt"))
            self.assertEqual(paths["FACTS_DIR"], os.path.join(tmp, "facts"))
            self.assertEqual(paths["WEEK_FILE"], os.path.join(tmp, "week.json"))
            self.assertEqual(paths["HISTORY_FILE"], os.path.join(tmp, "history.json"))

    def test_saves_create_data_dir_and_are_atomic(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "nested" / "data"
            cache = data / "sources_cache.json"
            history = data / "history.json"
            with patch.object(server, "DATA_DIR", str(data)), \
                 patch.object(server, "SOURCES_CACHE", str(cache)):
                server.save_sources()
            self.assertTrue(cache.exists())
            self.assertFalse(Path(str(cache) + ".tmp").exists())
            self.assertIsInstance(json.loads(cache.read_text()), dict)
            with patch.object(server, "DATA_DIR", str(data)), \
                 patch.object(server, "HISTORY_FILE", str(history)), \
                 patch.object(server, "SENSORS", {60: {"t": 21.5}}):
                server.history_save()
            self.assertEqual(json.loads(history.read_text())["samples"]["60"], {"t": 21.5})
            self.assertFalse(Path(str(history) + ".tmp").exists())


class WeekCacheTests(unittest.IsolatedAsyncioTestCase):
    async def test_refresh_once_writes_atomically_and_updates(self):
        days = week.dates()

        async def fake_weather(_session, _days):
            return {days[0]: {"t": 21, "i": "cloud"}}

        async def fake_report(_session, _day):
            return 10

        cache = {days[0]: {"n": 5, "t": 2, "i": "sun"}}
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(week, "weather", fake_weather), \
             patch.object(week, "report", fake_report):
            path = Path(tmp) / "state" / "week.json"
            await week.refresh_once(None, cache, path)
            self.assertTrue(path.exists())
            self.assertFalse(path.with_suffix(".tmp").exists())
            self.assertEqual(cache[days[0]], {"n": 5, "t": 21, "i": "cloud"})
            self.assertEqual(cache[days[-1]]["n"], 10)
            self.assertEqual(week.load_cache(path), cache)

    async def test_source_error_keeps_last_good_cache(self):
        days = week.dates()
        old = {"n": 7, "t": 15, "i": "rain"}
        cache = {days[0]: dict(old)}

        async def fail(*_args):
            raise ValueError("источник недоступен")

        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(week, "weather", fail), \
             patch.object(week, "report", fail):
            path = Path(tmp) / "week.json"
            path.write_text(json.dumps(cache), encoding="utf-8")
            await week.refresh_once(None, cache, path)
            self.assertEqual(cache[days[0]], old)
            saved = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(saved[days[0]], old)

    def test_load_cache_ignores_broken_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "week.json"
            self.assertEqual(week.load_cache(path), {})
            path.write_text("{не json", encoding="utf-8")
            self.assertEqual(week.load_cache(path), {})
            path.write_text('{"2026-12-25": {"n": 3}, "bad": 1}', encoding="utf-8")
            self.assertEqual(week.load_cache(path), {"2026-12-25": {"n": 3}})


class WeekWorkerTests(unittest.TestCase):
    def test_week_worker_registered_once(self):
        app = pi_server.build_app()
        callbacks = [cb for cb in app.on_startup
                     if getattr(cb, "__name__", "") == "start_week_worker"]
        self.assertEqual(len(callbacks), 1)
        pi_server.build_app()
        callbacks = [cb for cb in app.on_startup
                     if getattr(cb, "__name__", "") == "start_week_worker"]
        self.assertEqual(len(callbacks), 1)


if __name__ == "__main__":
    unittest.main()
