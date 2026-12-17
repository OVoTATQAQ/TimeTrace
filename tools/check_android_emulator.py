"""End-to-end check of the built APK on the disposable GitHub-hosted AVD only.

The app-op changes in this test simulate a user's grant and revocation. Never
run against a connected phone or write snapshots to logs or uploaded artifacts.
"""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time
import xml.etree.ElementTree as ET

from merge_report import get_report, load_segments, validate_segment

PACKAGE = "org.timetrace.app"
SERIAL = "emulator-5554"
APK = Path("apps/android/app/build/outputs/apk/debug/app-debug.apk")
DUMP = "/sdcard/timetrace-ci.xml"
last_window = []
dump_status = ""


def adb(*args, check=True, timeout=35):
    return subprocess.run(
        ["adb", "-s", SERIAL, *args], check=check, timeout=timeout,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    ).stdout


def shell(*args, check=True):
    return adb("shell", *args, check=check).decode("utf-8", errors="replace").strip()


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def window():
    global last_window, dump_status
    # Retain only the current UI hierarchy in memory. Never upload UI dumps.
    dump_status = shell("uiautomator", "dump", DUMP, check=False)
    try:
        tree = ET.fromstring(adb("exec-out", "cat", DUMP))
        last_window = [node.attrib for node in tree.iter("node")]
        return last_window
    except ET.ParseError:
        return []
    finally:
        shell("rm", "-f", DUMP)


def wait_for(predicate, description, seconds=40):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.4)
    # Only emit UI metadata and known labels from the disposable test device.
    print("Hierarchy status:", dump_status[:130], flush=True)
    known = ("请先", "已获得", "读取", "导出", "打开使用", "未发现", "共 ", "TimeTrace",
             "Save", "SAVE", "Allow", "OK", "Close app", "Cancel", "Continue", "Got it")
    for node in last_window[:35]:
        value = node.get("text", "")
        label = next((key for key in known if value.startswith(key)), "-")
        print(node.get("package"), node.get("class"), node.get("resource-id"),
              label, len(value), node.get("enabled"), flush=True)
    for line in shell("dumpsys", "window", "windows", check=False).splitlines():
        if "mCurrentFocus" in line or "mFocusedApp" in line:
            print(line[:180], flush=True)
    for line in shell("logcat", "-d", "-b", "crash", "-t", "40", check=False).splitlines():
        if PACKAGE in line or "Exception" in line or "Error:" in line:
            print(line[:220], flush=True)
    raise RuntimeError(f"Timed out waiting for {description}")


def find(predicate, description):
    return wait_for(lambda: next((n for n in window() if predicate(n)), None), description)


def control(prefix):
    return find(lambda n: n.get("package") == PACKAGE and n.get("text", "").startswith(prefix), prefix)


def tap(node):
    require(node.get("enabled") == "true", "Expected an enabled control")
    left, top, right, bottom = map(int, re.findall(r"-?\d+", node["bounds"]))
    require(right > left and bottom > top, "Control is outside the visible viewport")
    shell("input", "tap", str((left + right) // 2), str((top + bottom) // 2))


def launch():
    # Starting an existing task can otherwise leave its child Settings screen on top.
    result = shell("am", "start", "-W", "--activity-clear-top", "-n", PACKAGE + "/.MainActivity")
    require("Status: ok" in result, "Activity start failed")


def snapshot():
    return adb("exec-out", "run-as", PACKAGE, "cat", "files/segments.jsonl", check=False)


def main():
    require(os.environ.get("GITHUB_ACTIONS") == "true", "Run only on the dedicated CI emulator")
    require(adb("emu", "avd", "name").decode().splitlines()[0].strip() == "timetrace-ci",
            "Unexpected emulator name")
    require("1" in (shell("getprop", "ro.kernel.qemu"), shell("getprop", "ro.boot.qemu")),
            "Refusing to change permissions outside an emulator")
    require(not shell("pm", "path", PACKAGE, check=False).startswith("package:"),
            "Requires a fresh virtual device")
    require(APK.is_file(), "Debug APK missing")
    require(b"Success" in adb("install", "-t", str(APK), timeout=90), "Installation failed")
    shell("input", "keyevent", "KEYCODE_WAKEUP")
    shell("wm", "dismiss-keyguard")
    shell("input", "keyevent", "KEYCODE_HOME")
    launch()
    control("请先在系统设置")
    tap(control("读取最近 24 小时"))
    control("请先在系统设置")
    require(control("导出上次快照")["enabled"] == "false", "Fresh install unexpectedly has a snapshot")
    print("Fresh install and refused access passed.", flush=True)

    tap(control("打开使用情况访问设置"))
    find(lambda n: n.get("package") == "com.android.settings" and n.get("text") == "TimeTrace",
         "TimeTrace in Usage Access settings")
    shell("appops", "set", PACKAGE, "GET_USAGE_STATS", "allow")
    # The grant was simulated inside the AVD. Follow the normal Back path to
    # MainActivity so that onResume re-checks access in the original activity.
    shell("input", "keyevent", "KEYCODE_BACK")
    control("已获得使用情况访问权限")
    print("Settings navigation and access change on resume passed.", flush=True)
    tap(control("读取最近 24 小时"))
    control("共")
    raw = snapshot()
    rows = [validate_segment(json.loads(line)) for line in raw.splitlines() if line.strip()]
    require(rows and all(r["source"] == "android_usage_events" for r in rows),
            "No completed Android observations")
    require(any(r["app_id"] == "android:com.android.settings" for r in rows),
            "Controlled switch to Settings missing from events")
    print("Granted access and controlled app switches produced valid v1 records.", flush=True)

    tap(control("导出上次快照"))
    save = find(lambda n: n.get("package", "").endswith(".documentsui") and
                n.get("enabled") == "true" and (n.get("text", "").casefold() in {"save", "保存"}
                or n.get("resource-id", "").endswith(":id/button1")),
                "Android document picker Save button")
    tap(save)
    control("导出上次快照")
    def local_exports():
        output = shell("find", "/storage/emulated/0", "-name", "timetrace-android.jsonl", check=False)
        return [p for p in output.splitlines()
                if p.startswith("/storage/emulated/0/") and p.endswith("/timetrace-android.jsonl")]

    paths = wait_for(local_exports, "locally exported JSONL")
    require(len(paths) == 1, "Document picker did not save exactly one local file")
    wait_for(lambda: adb("exec-out", "cat", paths[0], check=False) == raw, "byte-identical export")
    with tempfile.TemporaryDirectory() as directory:
        file = Path(directory) / "snapshot.jsonl"
        file.write_bytes(raw)
        once, twice = load_segments([file]), load_segments([file, file])
        require(once and get_report(once) == get_report(twice), "Offline import was not idempotent")
    print("System file picker, byte-for-byte export and duplicate offline import passed.", flush=True)

    shell("am", "force-stop", PACKAGE)
    shell("appops", "set", PACKAGE, "GET_USAGE_STATS", "ignore")
    launch()
    control("请先在系统设置")
    tap(control("读取最近 24 小时"))
    control("请先在系统设置")
    require(control("导出上次快照")["enabled"] == "true" and snapshot() == raw,
            "Revocation should block new reads while preserving the last snapshot")
    print("Restart, revocation and snapshot retention passed.", flush=True)


if __name__ == "__main__":
    main()
