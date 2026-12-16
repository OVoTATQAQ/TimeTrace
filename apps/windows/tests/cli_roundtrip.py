"""Integration check against the independent Python report. No real desktop sampling."""
import csv
from datetime import date
import json
from pathlib import Path
import random
import sqlite3
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools import merge_report  # noqa: E402

EXE, RECORDER = (Path(arg).resolve() for arg in sys.argv[1:3])
del sys.argv[1:3]


class IntegrationTests(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        self.addCleanup(self.scratch.cleanup)
        self.work = Path(self.scratch.name)

    def cli(self, *args, expected=0):
        result = subprocess.run([EXE, *args, "--data-dir", self.work], cwd=self.work,
                                capture_output=True, timeout=15)
        self.assertEqual(result.returncode, expected, result.stderr.decode("utf8", errors="replace"))
        return result

    def test_process_interruption_recovers_once(self):
        (self.work / "test-sentinel").touch()
        for mode, code in [("--interrupt", 42), ("--recover", 0), ("--recover", 3)]:
            result = subprocess.run([RECORDER, mode], cwd=self.work, timeout=15)
            self.assertEqual(result.returncode, code)
        report = json.loads(self.cli("report").stdout)
        self.assertEqual((report["segments"], report["unique_ms"]), (1, 5000))

    def test_cross_language_aggregation_import_export_and_deletion_guard(self):
        rng = random.Random(700)
        path = self.work / "离线记录.jsonl"
        with path.open("w", encoding="utf-8-sig") as out:
            for i in range(1200):
                start = rng.randrange(1792857600000, 1793116800000)
                app = rng.choice(["windows:Editor.exe", "windows:测试.exe", "android:org.example"])
                row = {"segment_id": str(i), "device_id": rng.choice(["a", "b", "c"]), "app_id": app,
                       "start_ms": start, "end_ms": start + rng.randint(1, 3_600_000),
                       "source": "android_usage_events" if app.startswith("android:") else "windows_foreground_poll",
                       "confidence": rng.choice(["observed", "estimated"])}
                print(json.dumps(row, ensure_ascii=False), file=out)
        rows = merge_report.load_segments([path])
        self.cli("import", path)
        again = self.cli("import", path)
        self.assertIn(b"duplicates 1200", again.stderr)
        self.assertFalse((self.work / "device_id.txt").exists())
        for offset in ("+08:00", "-05:30", "Z"):
            for device, app in (("", ""), ("b", ""), ("", "windows:测试.exe"), ("a", "android:org.example")):
                filtered = [r for r in rows if (not device or r["device_id"] == device)
                            and (not app or r["app_id"] == app)]
                expect = merge_report.get_report(filtered, date(2026, 10, 26), merge_report.parse_offset(offset))
                flags = ["--date", "2026-10-26", "--tz-offset", offset]
                if device:
                    flags.extend(["--device", device])
                if app:
                    flags.extend(["--app", app])
                self.assertEqual(json.loads(self.cli("report", *flags).stdout), expect)
        backup, sheet = self.work / "out.jsonl", self.work / "report.csv"
        self.cli("export", backup)
        self.assertCountEqual(merge_report.load_segments([backup]), rows)
        self.cli("export", backup, expected=1)
        self.cli("export", sheet)
        with sheet.open(encoding="utf-8-sig", newline="") as stream:
            self.assertEqual(len(list(csv.DictReader(stream))), 1200)
        self.cli("report", "--date", "2026-02-29", expected=1)
        self.cli("report", "--from-ms", "2", "--to-ms", "1", expected=1)
        self.cli("report", "--date", "2026-10-26", "--tz-offset", "+14:01", expected=1)
        self.cli("collect", "--no-such-flag", expected=1)
        bad = self.work / "bad.jsonl"
        bad.write_bytes(b"bad\n" + json.dumps(dict(rows[0], end_ms=rows[0]["end_ms"] + 1)).encode())
        failure = self.cli("import", bad, expected=2)
        self.assertIn(b"invalid 1, conflicts 1", failure.stderr)
        db = sqlite3.connect(self.work / "timetrace.sqlite3")
        try:
            self.assertEqual(db.execute("PRAGMA integrity_check").fetchone(), ("ok",))
            self.assertEqual(db.execute("PRAGMA foreign_key_check").fetchall(), [])
            self.assertEqual(db.execute("SELECT COUNT(*) FROM activity_segments").fetchone(), (1200,))
        finally:
            db.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
