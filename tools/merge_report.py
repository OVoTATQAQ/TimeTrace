#!/usr/bin/env python3
"""TimeTrace v0.1 offline report: merge Windows and Android JSONL events.

No third-party Python dependencies. Nothing leaves the machine.

Usage: python tools/merge_report.py path1.jsonl path2.jsonl --tz-offset +08:00 --date 2026-10-26
"""
import argparse
from collections import defaultdict
from datetime import date, datetime, timedelta, timezone
import json
from pathlib import Path
import re
import sys
from tempfile import NamedTemporaryFile

REQUIRED = {"segment_id", "device_id", "app_id", "start_ms", "end_ms", "source", "confidence"}


SOURCES = {"windows_foreground_poll", "android_usage_events"}
CONFIDENCES = {"observed", "estimated"}


def _unique_keys(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError("duplicate field")
        obj[key] = value
    return obj


def validate_segment(row):
    """Mirror activity-segment.schema.json v1 plus the half-open interval rule."""
    if not isinstance(row, dict) or row.keys() != REQUIRED:
        raise ValueError("expected exactly the seven v1 fields")
    for field in ("segment_id", "device_id", "app_id", "source", "confidence"):
        value = row[field]
        if not isinstance(value, str) or not value:
            raise ValueError(f"invalid {field}")
        value.encode("utf-8")  # Reject unpaired surrogates before rendering or exporting.
    if row["source"] not in SOURCES or row["confidence"] not in CONFIDENCES:
        raise ValueError("unknown source or confidence")
    start, end = row["start_ms"], row["end_ms"]
    if type(start) is not int or type(end) is not int or not 0 <= start < end:
        raise ValueError("invalid interval")
    return row


def load_segments(paths):
    seen_ids = {}
    seen_intervals = set()
    result = []
    for filename in paths:
        with Path(filename).open("rb") as stream:
            for line_no, raw in enumerate(stream, 1):
                if not raw.strip():
                    continue
                try:
                    line = raw.decode("utf-8-sig" if line_no == 1 else "utf-8")
                    if not line.strip():
                        continue
                    row = validate_segment(json.loads(line, object_pairs_hook=_unique_keys))
                    identity = (row["device_id"], row["segment_id"])
                    previous = seen_ids.setdefault(identity, row)
                    if previous != row:
                        raise ValueError("conflicting segment ID on the same device")
                    interval = (row["device_id"], row["app_id"], row["start_ms"], row["end_ms"])
                    if interval not in seen_intervals:
                        seen_intervals.add(interval)
                        result.append(row)
                except (ValueError, RecursionError) as ex:
                    # Never echo a rejected row, arbitrary field value or malformed bytes.
                    if isinstance(ex, (UnicodeError, json.JSONDecodeError, RecursionError)):
                        reason = "invalid UTF-8 or JSON"
                    else:
                        reason = str(ex)
                    print(f"Warning: skipped {filename}:{line_no}: {reason}", file=sys.stderr)
    return result


def union_ms(intervals):
    """Union duration (ms) of half-open intervals; prevent cross-device double counting."""
    merged = 0
    right = None
    for start, end in sorted(intervals):
        if right is None or start >= right:
            merged += end - start
            right = end
        elif end > right:
            merged += end - right
            right = end
    return merged


def parse_offset(value):
    if value == "Z":
        return timezone.utc
    match = re.fullmatch(r"([+-])(\d\d):(\d\d)", value)
    if not match:
        raise argparse.ArgumentTypeError("use a timezone offset such as +08:00 or Z")
    hours, minutes = int(match.group(2)), int(match.group(3))
    if hours > 14 or minutes > 59 or (hours == 14 and minutes != 0):
        raise argparse.ArgumentTypeError("invalid timezone offset")
    sign = 1 if match.group(1) == "+" else -1
    return timezone(sign * timedelta(hours=hours, minutes=minutes))


def get_report(rows, local_date=None, tz=timezone(timedelta(hours=8))):
    begin_ms = end_ms = None
    if local_date is not None:
        # UTC timedelta arithmetic also works at the edges of the calendar on Windows.
        local_begin = datetime.combine(local_date, datetime.min.time(), tzinfo=tz)
        epoch = datetime(1970, 1, 1, tzinfo=timezone.utc)
        begin_ms = (local_begin - epoch) // timedelta(milliseconds=1)
        if local_date == date.max:
            end_ms = begin_ms + 86_400_000
        else:
            following = local_begin + timedelta(days=1)
            end_ms = (following - epoch) // timedelta(milliseconds=1)
    spans = []
    per_device_spans = defaultdict(list)
    per_app_spans = defaultdict(list)
    for row in rows:
        start = max(row["start_ms"], begin_ms) if begin_ms is not None else row["start_ms"]
        end = min(row["end_ms"], end_ms) if end_ms is not None else row["end_ms"]
        if end <= start:
            continue
        spans.append((start, end))
        per_device_spans[row["device_id"]].append((start, end))
        per_app_spans[row["app_id"]].append((start, end))
    # Multiple activities from a single device must not inflate its active time.
    per_device = {name: union_ms(ranges) for name, ranges in per_device_spans.items()}
    per_app = {name: union_ms(ranges) for name, ranges in per_app_spans.items()}
    device_total_ms = sum(per_device.values())
    unique_ms = union_ms(spans)
    return {
        "segments": len(spans),
        "device_total_ms": device_total_ms,
        "unique_ms": unique_ms,
        "overlap_ms": device_total_ms - unique_ms,
        "per_device_ms": dict(sorted(per_device.items())),
        "per_app_ms": dict(sorted(per_app.items(), key=lambda pair: (-pair[1], pair[0]))),
    }


def write_report(output, report, files):
    """Prevent a mistyped --json destination from replacing the original log."""
    if output.exists() and any(output.samefile(source) for source in files):
        raise ValueError("report destination must differ from every input file")
    tmp = NamedTemporaryFile(mode="w", encoding="utf-8", dir=output.parent, delete=False)
    temp = Path(tmp.name)
    try:
        with tmp:
            json.dump(report, tmp, indent=2, ensure_ascii=False)
            tmp.write("\n")
        temp.replace(output)
    finally:
        temp.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", help="One or more TimeTrace JSONL files")
    parser.add_argument("--date", type=date.fromisoformat, help="Local date YYYY-MM-DD")
    parser.add_argument("--tz-offset", type=parse_offset, default=timezone(timedelta(hours=8)),
                        help="Local fixed timezone offset, default +08:00 (Beijing/Singapore)")
    parser.add_argument("--json", type=Path, help="Write machine-readable aggregate report to path")
    args = parser.parse_args()
    try:
        report = get_report(load_segments(args.files), args.date, args.tz_offset)
        if args.json:
            write_report(args.json, report, args.files)
    except (OSError, ValueError) as ex:
        parser.error(str(ex))
    def minutes(ms):
        tenths = (ms + 3000) // 6000
        return f"{tenths // 10}.{tenths % 10} min"

    def label(value):
        return "".join(c if c.isprintable() else f"\\u{ord(c):04x}" for c in value)

    print("TimeTrace offline report")
    print(f"Segments: {report['segments']}")
    print(f"Device cumulative time: {minutes(report['device_total_ms'])}")
    print(f"At least one device active (union): {minutes(report['unique_ms'])}")
    print(f"Overlapping time: {minutes(report['overlap_ms'])}")
    print("Per device:")
    for device, ms in report["per_device_ms"].items():
        print(f"  {label(device)}: {minutes(ms)}")
    print("Top apps:")
    for app, ms in list(report["per_app_ms"].items())[:15]:
        print(f"  {label(app)}: {minutes(ms)}")
    if args.json:
        print(f"Wrote {args.json}")


if __name__ == "__main__":
    main()
