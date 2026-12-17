#pragma once

#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct sqlite3;

namespace timetrace {

using Millis = std::int64_t;
namespace fs = std::filesystem;

struct Record {
    std::string segment_id, device_id, app_id;
    Millis start_ms = 0, end_ms = 0;
    std::string source = "windows_foreground_poll", confidence = "observed";
    bool operator==(const Record&) const = default;
};

struct Query {
    Millis begin = 0, end = std::numeric_limits<Millis>::max();
    std::string device, app;
};

struct Summary {
    Millis device_total_ms = 0, unique_ms = 0;
    std::map<std::string, Millis> per_device_ms, per_app_ms;
    [[nodiscard]] Millis overlap_ms() const { return device_total_ms - unique_ms; }
};

struct ImportResult {
    std::size_t inserted = 0, duplicate = 0, invalid = 0, conflicts = 0;
    std::vector<std::size_t> problem_lines;
    Millis latest_end = 0; // From accepted rows in this file, including exact duplicates.
};

struct Preferences {
    int idle_seconds = 120;
    std::set<std::string> exclusions;
    int offset_minutes = 480;
};

enum class InsertResult { inserted, duplicate, conflict };
enum class Format { jsonl, csv };

[[nodiscard]] Summary summarize(const std::vector<Record>& rows, const Query& query = {});
[[nodiscard]] Query calendar_day(int year, unsigned month, unsigned day, int offset_minutes);
[[nodiscard]] std::optional<Record> parse_record(const std::string& line);
[[nodiscard]] bool valid_record(const Record& row);
[[nodiscard]] std::string serialize(const Record& row);
[[nodiscard]] std::string summary_json(const Summary& summary, std::size_t count);
void export_records(const fs::path& file, const std::vector<Record>& rows,
                    Format format, bool replace = false);

// Single-threaded connection. Concurrent readers use separate connections.
// All persisted strings are UTF-8 and all timestamps are UTC milliseconds.
class Store {
public:
    explicit Store(const fs::path& database);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    [[nodiscard]] InsertResult insert(const Record& row);
    [[nodiscard]] ImportResult import_jsonl(const fs::path& file);
    [[nodiscard]] std::optional<ImportResult> migrate_legacy(const fs::path& file);
    // Return original records intersecting the window. Only aggregation clips them.
    [[nodiscard]] std::vector<Record> query(const Query& query = {}) const;
    [[nodiscard]] std::vector<std::string> devices() const;
    [[nodiscard]] bool has_checkpoint(const std::string& device = {}) const;
    [[nodiscard]] bool is_android(const std::string& device) const;
    [[nodiscard]] Millis count(const std::string& device = {}) const;
    [[nodiscard]] std::size_t erase_device(const std::string& device);
    [[nodiscard]] Preferences preferences() const;
    void set_preferences(const Preferences& preferences);

    void checkpoint(const Record& row);
    void finish(const Record& row);
    [[nodiscard]] bool recover(const std::string& device);

private:
    sqlite3* db_ = nullptr;
    fs::path legacy_file_;
    void migrate();
    ImportResult import_locked(const fs::path& file);
};

} // namespace timetrace
