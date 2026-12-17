#include "capture.h"
#include "storage.h"
#include "windows_platform.h"

#include <sqlite3.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace timetrace;

namespace {
void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

template<class Action> void must_fail(Action action, const char* what) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(what);
}

struct Scratch {
    fs::path path = fs::temp_directory_path() / ("timetrace-test-" + make_guid());
    Scratch() { fs::create_directory(path); }
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

std::string read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void raw_sql(const fs::path& db, const char* sql) {
    sqlite3* handle = nullptr;
    check(sqlite3_open(to_utf8(db.wstring()).c_str(), &handle) == SQLITE_OK, "open test db");
    const auto code = sqlite3_exec(handle, sql, nullptr, nullptr, nullptr);
    sqlite3_close(handle);
    check(code == SQLITE_OK, "prepare test database");
}

void storage() {
    Scratch scratch;
    auto db = scratch.path / L"测试目录" / L"time.sqlite3";
    const auto old = scratch.path / L"segments.jsonl";
    const Record pc{"one", "pc", "windows:编辑器.exe", 0, 60000};
    const Record phone{"one", "phone", "android:test", 30000, 90000, "android_usage_events", "estimated"};
    auto duplicate = pc;
    duplicate.segment_id = "two";
    auto conflict = duplicate;
    conflict.end_ms += 5000;
    const auto source = "\xef\xbb\xbf" + serialize(pc) + "\r\n\n" + serialize(pc) + "\n" +
        serialize(duplicate) + "\n" + serialize(conflict) + "\n" + std::string(1'048'580, 'x') +
        "\n{\"broken\":0}\n" + serialize(phone);
    std::ofstream(old, std::ios::binary) << source;
    {
        Store store(db);
        const auto result = store.migrate_legacy(old);
        check(result && result->inserted == 2 && result->duplicate == 2 &&
              result->invalid == 2 && result->conflicts == 1, "idempotent import and conflicts");
        check(result->problem_lines == std::vector<std::size_t>{5,6,7}, "line diagnostics");
        check(!store.migrate_legacy(old), "migrate only once");
        check(read(old) == source, "legacy input untouched");
        check(store.insert(pc) == InsertResult::duplicate, "exact duplicate");
        check(store.insert(conflict) == InsertResult::conflict, "alias conflict preserved");
        check(store.query() == std::vector<Record>{pc, phone}, "deterministic order");
        check(store.query({60000, 90000, {}, {}}) == std::vector<Record>{phone}, "half-open bound");
        check(store.query({0, 80000, "pc", pc.app_id}).size() == 1, "device + app");
        check(store.query({0, 90000, "' OR 1=1 --", {}}).empty(), "parameterized query");
        const auto stats = summarize(store.query(), {15000, 75000, {}, {}});
        check(stats.unique_ms == 60000 && stats.device_total_ms == 90000 &&
              stats.overlap_ms() == 30000 && stats.per_app_ms.at(phone.app_id) == 45000, "clipped union");

        const auto backup = scratch.path / L"备份.jsonl";
        export_records(backup, store.query(), Format::jsonl);
        must_fail([&] { export_records(backup, {}, Format::jsonl); }, "overwrite refused");
        check(store.import_jsonl(backup).duplicate == 2, "round trip");
        const auto csv = scratch.path / "report.csv";
        auto risky = pc;
        risky.app_id = " =SUM(1,2)\"";
        export_records(csv, {risky}, Format::csv);
        check(read(csv).find("\"' =SUM(1,2)\"\"\"") != std::string::npos, "safe spreadsheet cells");
        auto invalid = pc;
        invalid.end_ms = -1;
        const auto before = read(backup);
        must_fail([&]{ export_records(backup, {pc, invalid}, Format::jsonl, true); }, "reject bad export");
        check(read(backup) == before, "failed export preserved original");
        must_fail([&]{ (void)store.insert(invalid); }, "reject invalid interval");

        store.set_preferences({30, {"windows:编辑器.exe", "windows:Editor.exe"}, -300});
        must_fail([&]{ store.set_preferences({60, {"windows:C:\\bad.exe"}, 0}); }, "bad exclusion");
        Store reader(db);
        const auto prefs = reader.preferences();
        check(prefs.idle_seconds == 30 && prefs.offset_minutes == -300 &&
              excluded("windows:EDITOR.EXE", prefs) && !excluded("windows:other.exe", prefs),
              "preferences atomic, case-insensitive filename");
        check(store.erase_device("pc") == 1 && reader.devices() == std::vector<std::string>{"phone"},
              "device-specific delete");
        check(!store.migrate_legacy(old), "legacy data must not reappear after erase");
        check(store.insert(conflict) == InsertResult::inserted, "delete cascades to alias keys");
    }
    {
        Store reopened(db);
        check(reopened.query().size() == 2 && !reopened.migrate_legacy(old), "reopen after migration");
    }
    raw_sql(db, "DROP TABLE checkpoints; DROP TABLE preferences; DROP TABLE interval_aliases;"
                "DROP TABLE exclusions; PRAGMA user_version=1;");
    {
        Store upgraded(db);
        check(upgraded.query().size() == 2 && upgraded.preferences().idle_seconds == 120, "schema v1 to v2");
    }
    raw_sql(db, "PRAGMA user_version=99");
    must_fail([&]{ Store too_new(db); }, "newer schema must be refused");
    const auto foreign = scratch.path / "unrelated.db";
    raw_sql(foreign, "CREATE TABLE important(x); INSERT INTO important VALUES(1)");
    const auto original = read(foreign);
    must_fail([&]{ Store other(foreign); }, "foreign DB refused");
    check(read(foreign) == original, "foreign DB unchanged");
}

void json_tests() {
    const Record row{"s", "d", "windows:\"甲\".exe", 100, 200};
    const auto good = serialize(row);
    check(parse_record(good) == row, "JSONL roundtrip");
    auto control = row;
    control.app_id += "\t\x01";
    check(parse_record(serialize(control)) == control, "escape control bytes in v1");
    check(!parse_record("{\"app_id\":\"bad\"," + good.substr(1)), "duplicate keys");
    check(!parse_record("{\"other\":1," + good.substr(1)), "extra field");
    check(!parse_record(std::string(5000, '[')), "excessive nesting");
    check(!parse_record(good + std::string(1, '\0')), "embedded NUL");
    for (const auto& value : {"true", "-1", "10.1", "201", "9999999999999999999999999"}) {
        auto line = good;
        line.replace(line.find("100"), 3, value);
        check(!parse_record(line), "invalid timestamp");
    }
    auto unknown = good;
    unknown.replace(unknown.find("observed"), 8, "unknown");
    check(!parse_record(unknown), "unknown confidence");
    const auto day = calendar_day(2026, 10, 26, 480);
    check(day.begin == 1792944000000 && day.end == 1793030400000, "fixed offset midnight");
    must_fail([]{ (void)calendar_day(2025, 2, 29, 0); }, "invalid leap day");
}

void manual_legacy_import() {
    Scratch scratch;
    Store store(scratch.path / "timetrace.sqlite3");
    const auto old = scratch.path / "segments.jsonl";
    const Record row{"first", "old-pc", "windows:Example.exe", 100, 200};
    auto conflict = row;
    conflict.end_ms = 900;
    export_records(old, {row, conflict}, Format::jsonl);
    const auto stats = store.import_jsonl(old);
    check(stats.latest_end == 200 && stats.conflicts == 1, "Ignore conflicting timestamps when selecting import day");
    check(store.erase_device("old-pc") == 1 && !store.migrate_legacy(old) && store.count() == 0,
          "Never re-import deleted records after explicit legacy import");
    check(store.import_jsonl(old).inserted == 1, "Manual re-import remains possible");
}

void recovery() {
    Scratch scratch;
    const auto db = scratch.path / "capture.db";
    std::string device;
    {
        Store store(db);
        store.set_preferences({120, {"windows:Private.exe"}, 480});
        Capture capture(store, scratch.path);
        device = capture.device();
        must_fail([&]{ Capture other(store, scratch.path); }, "single instance");
        capture.sample(1000, "windows:private.EXE");
        capture.sample(2000, "windows:Demo.exe");
        capture.sample(7000, "windows:Demo.exe");
        capture.sample(9000, "windows:Demo.exe");
        check(store.query().empty() && capture.active()->start_ms == 2000, "exclude before write");
        check(store.has_checkpoint() && store.has_checkpoint(device) &&
              store.devices() == std::vector<std::string>{device}, "checkpoint-only device remains manageable");
    }
    {
        Store store(db);
        Capture capture(store, scratch.path);
        check(capture.recovered() && capture.device() == device, "recover observed part on restart");
        check(!store.has_checkpoint() && !store.recover(device), "second recovery no-op");
        const auto recovered = store.query();
        check(recovered.size() == 1 && recovered[0].start_ms == 2000 && recovered[0].end_ms == 7000,
              "restart must not extend the interval");
        capture.sample(1'000'000, "windows:Other.exe");
        capture.sample(1'005'000, "windows:Other.exe");
        capture.sample(1'006'000, "");
        check(!store.recover(device) && store.query().size() == 2, "close and clear checkpoint together");
        store.checkpoint({recovered[0].segment_id, device, "windows:Conflict.exe", 100, 200});
        must_fail([&]{ (void)store.recover(device); }, "do not silently replace conflicting recovery");
        must_fail([&]{ (void)store.recover(device); }, "failed transaction preserved checkpoint");
        check(store.erase_device(device) == 2 && !store.recover(device), "delete includes checkpoints");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--interrupt") {
            // Only run from a disposable directory prepared by cli_roundtrip.py.
            if (!fs::exists("test-sentinel")) return 1;
            Store store("timetrace.sqlite3");
            Capture capture(store, fs::current_path());
            capture.sample(1000, "windows:Test.exe");
            capture.sample(6000, "windows:Test.exe");
            capture.sample(8000, "windows:Test.exe");
            std::_Exit(42); // Bypass all destructors and leave the WAL for the next process.
        }
        if (argc == 2 && std::string(argv[1]) == "--recover") {
            if (!fs::exists("test-sentinel")) return 1;
            Store store("timetrace.sqlite3");
            Capture capture(store, fs::current_path());
            return capture.recovered() ? 0 : 3;
        }
        json_tests();
        storage();
        manual_legacy_import();
        recovery();
        std::cout << "Storage, migration, exchange, analytics and recovery passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
