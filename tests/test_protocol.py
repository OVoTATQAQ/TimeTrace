import argparse
from contextlib import redirect_stderr
from datetime import date, timedelta
from io import StringIO
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import unittest

from tools import merge_report as report

ROOT = Path(__file__).resolve().parents[1]
DEMO = ROOT / "protocol" / "examples" / "demo.jsonl"
ROW = json.loads(DEMO.read_text(encoding="utf-8").splitlines()[0])


class ProtocolTests(unittest.TestCase):
    def test_validation_matches_v1_schema(self):
        schema = json.loads((ROOT / "protocol" / "activity-segment.schema.json").read_text("utf-8"))
        self.assertEqual(set(schema["required"]), report.REQUIRED)
        self.assertEqual(set(schema["properties"]), report.REQUIRED)
        self.assertFalse(schema["additionalProperties"])
        self.assertEqual(set(schema["properties"]["source"]["enum"]), report.SOURCES)
        self.assertEqual(set(schema["properties"]["confidence"]["enum"]), report.CONFIDENCES)
        for source in report.SOURCES:
            for confidence in report.CONFIDENCES:
                report.validate_segment(dict(ROW, source=source, confidence=confidence))

    def test_invalid_rows(self):
        invalid = [
            [], None, {}, dict(ROW, extra=True), dict(ROW, start_ms=True),
            dict(ROW, start_ms=-1), dict(ROW, start_ms=0.5), dict(ROW, end_ms=ROW["start_ms"]),
            dict(ROW, confidence="certain"), dict(ROW, source="other"),
            dict(ROW, source=[]), dict(ROW, app_id="\ud800"),
        ]
        for key in ROW:
            invalid.append({k: v for k, v in ROW.items() if k != key})
            invalid.append(dict(ROW, **{key: ""}))
        for row in invalid:
            with self.subTest(row=row), self.assertRaises(ValueError):
                report.validate_segment(row)

    def load_bytes(self, payload):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "sample.jsonl"
            path.write_bytes(payload)
            log = StringIO()
            with redirect_stderr(log):
                rows = report.load_segments([path])
            return rows, log.getvalue()

    def test_corrupt_lines_do_not_hide_valid_data_or_leak_values(self):
        row = json.dumps(ROW).encode()
        duplicate_key = b'{"app_id":"PRIVATE",' + row[1:]
        second = dict(ROW, segment_id="2", app_id="windows:学习.exe")
        payload = b"\xef\xbb\xbf" + row + b"\r\n\xffPRIVATE\n" + duplicate_key + b"\n{PRIVATE\n\n"
        rows, log = self.load_bytes(payload + json.dumps(second, ensure_ascii=False).encode())
        self.assertEqual(rows, [ROW, second])
        self.assertEqual(log.count("Warning:"), 3)
        self.assertIn("sample.jsonl:3", log)
        self.assertNotIn("PRIVATE", log)

    def test_conflict_is_reported_even_after_interval_dedup(self):
        repeat = dict(ROW, segment_id="different")
        conflict = dict(repeat, app_id="windows:other.exe")
        other = dict(ROW, device_id="new-pc")
        rows, log = self.load_bytes(b"\n".join(json.dumps(r).encode() for r in
                                             (ROW, repeat, repeat, conflict, other)))
        self.assertEqual(rows, [ROW, other])
        self.assertEqual(log.count("conflicting segment ID"), 1)

    def test_demo_clips_midnight_and_overlaps(self):
        day = date(2026, 10, 26)
        rows = report.load_segments([DEMO, DEMO])
        today = report.get_report(rows, day)
        self.assertEqual(today["segments"], 3)
        self.assertEqual(today["device_total_ms"], 190 * 60_000)
        self.assertEqual(today["unique_ms"], 160 * 60_000)
        self.assertEqual(today["overlap_ms"], 30 * 60_000)
        self.assertEqual(report.get_report(rows, day - timedelta(days=1))["unique_ms"], 600_000)
        self.assertEqual(report.get_report(rows, day + timedelta(days=1))["segments"], 0)

    def test_offsets_and_extreme_dates(self):
        self.assertEqual(report.parse_offset("-05:30").utcoffset(None), timedelta(minutes=-330))
        for value in ["+14:01", "-24:00", "00:00", "+00:60", "UTC"]:
            with self.assertRaises(argparse.ArgumentTypeError):
                report.parse_offset(value)
        for day in [date.min, date.max]:
            self.assertEqual(report.get_report([ROW], day, report.parse_offset("+14:00"))["unique_ms"], 0)

    def test_randomized_union_matches_reference(self):
        rng = random.Random(41)
        for _ in range(100):
            spans = [(rng.randrange(50), rng.randrange(51, 100)) for _ in range(6)]
            spans += [(rng.randrange(5) + 100, rng.randrange(105, 120))]
            expected = set().union(*(range(a, b) for a, b in spans))
            self.assertEqual(report.union_ms(spans + spans), len(expected))

    def test_three_devices_count_excess_time(self):
        rows = [dict(ROW, device_id=device, start_ms=0, end_ms=10) for device in "abc"]
        result = report.get_report(rows)
        self.assertEqual((result["device_total_ms"], result["unique_ms"], result["overlap_ms"]),
                         (30, 10, 20))
        self.assertEqual(result["per_app_ms"], {ROW["app_id"]: 10})

    def test_cli_does_not_overwrite_inputs(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "records.jsonl"
            source.write_bytes(DEMO.read_bytes())
            args = [sys.executable, str(ROOT / "tools" / "merge_report.py"), str(source),
                    "--tz-offset=+08:00", "--date", "2026-10-26", "--json"]
            bad = subprocess.run(args + [str(source)], capture_output=True)
            self.assertNotEqual(bad.returncode, 0)
            self.assertEqual(source.read_bytes(), DEMO.read_bytes())
            self.assertNotIn(b"Traceback", bad.stderr)
            dest = Path(folder) / "report.json"
            subprocess.run(args + [str(dest)], capture_output=True, check=True)
            self.assertEqual(json.loads(dest.read_text("utf-8"))["unique_ms"], 9_600_000)

    def test_failed_write_preserves_previous_report(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "report.json"
            path.write_text("old", encoding="utf-8")
            with self.assertRaises(TypeError):
                report.write_report(path, {"bad": object()}, [DEMO])
            self.assertEqual(path.read_text("utf-8"), "old")
            self.assertEqual(list(Path(folder).iterdir()), [path])


if __name__ == "__main__":
    unittest.main()
