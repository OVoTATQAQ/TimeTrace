#include "storage.h"
#include "windows_platform.h"

#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace timetrace {
namespace {

[[noreturn]] void db_error(sqlite3* db) {
    throw std::runtime_error(std::string("SQLite: ") + sqlite3_errmsg(db));
}

void exec(sqlite3* db, const char* sql) {
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) db_error(db);
}

class Statement {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt_, nullptr) != SQLITE_OK) db_error(db_);
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    void reset() {
        if (sqlite3_reset(stmt_) != SQLITE_OK || sqlite3_clear_bindings(stmt_) != SQLITE_OK)
            db_error(db_);
    }
    void bind(int index, const std::string& value) {
        if (sqlite3_bind_text64(stmt_, index, value.data(), value.size(), SQLITE_TRANSIENT,
                                SQLITE_UTF8) != SQLITE_OK) db_error(db_);
    }
    void bind(int index, Millis value) {
        if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) db_error(db_);
    }
    void bind_row(const Record& row) {
        bind(1, row.segment_id);
        bind(2, row.device_id);
        bind(3, row.app_id);
        bind(4, row.start_ms);
        bind(5, row.end_ms);
        bind(6, row.source);
        bind(7, row.confidence);
    }
    bool step() {
        const int code = sqlite3_step(stmt_);
        if (code == SQLITE_ROW) return true;
        if (code == SQLITE_DONE) return false;
        db_error(db_);
    }
    Millis number(int index) const { return sqlite3_column_int64(stmt_, index); }
    std::string text(int index) const {
        const auto* ptr = sqlite3_column_text(stmt_, index);
        if (!ptr) db_error(db_);
        return {reinterpret_cast<const char*>(ptr), static_cast<std::size_t>(sqlite3_column_bytes(stmt_, index))};
    }
    Record row() const {
        return {text(0), text(1), text(2), number(3), number(4), text(5), text(6)};
    }
private:
    sqlite3* db_;
    sqlite3_stmt* stmt_ = nullptr;
};

Millis scalar(sqlite3* db, const char* sql) {
    Statement statement(db, sql);
    if (!statement.step()) throw std::runtime_error("Missing SQLite schema metadata");
    return statement.number(0);
}

class Transaction {
public:
    explicit Transaction(sqlite3* db) : db_(db) { exec(db_, "BEGIN IMMEDIATE"); }
    ~Transaction() { if (db_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit() {
        exec(db_, "COMMIT");
        db_ = nullptr;
    }
private:
    sqlite3* db_;
};

// Keep aliases for repeated intervals so a later reuse of a discarded ID is detectable.
class Inserter {
public:
    explicit Inserter(sqlite3* db) :
        db_(db),
        existing_(db, "SELECT segment_id,device_id,app_id,start_ms,end_ms,source,confidence "
                      "FROM activity_segments WHERE device_id=? AND segment_id=?"),
        alias_(db, "SELECT app_id,start_ms,end_ms,source,confidence FROM interval_aliases "
                   "WHERE device_id=? AND segment_id=?"),
        add_(db, "INSERT INTO activity_segments(segment_id,device_id,app_id,start_ms,end_ms,source,confidence)"
                 " VALUES(?,?,?,?,?,?,?) ON CONFLICT(device_id,app_id,start_ms,end_ms) DO NOTHING"),
        remember_(db, "INSERT INTO interval_aliases(segment_id,device_id,app_id,start_ms,end_ms,source,confidence)"
                      " VALUES(?,?,?,?,?,?,?)") {}

    InsertResult run(const Record& row) {
        if (!valid_record(row)) throw std::invalid_argument("Invalid activity interval");
        existing_.reset();
        existing_.bind(1, row.device_id);
        existing_.bind(2, row.segment_id);
        if (existing_.step())
            return existing_.row() == row ? InsertResult::duplicate : InsertResult::conflict;
        alias_.reset();
        alias_.bind(1, row.device_id);
        alias_.bind(2, row.segment_id);
        if (alias_.step()) {
            const bool same = alias_.text(0) == row.app_id && alias_.number(1) == row.start_ms &&
                alias_.number(2) == row.end_ms && alias_.text(3) == row.source && alias_.text(4) == row.confidence;
            return same ? InsertResult::duplicate : InsertResult::conflict;
        }
        add_.reset();
        add_.bind_row(row);
        add_.step();
        if (sqlite3_changes(db_) == 1) return InsertResult::inserted;
        remember_.reset();
        remember_.bind_row(row);
        remember_.step();
        return InsertResult::duplicate;
    }
private:
    sqlite3* db_;
    Statement existing_, alias_, add_, remember_;
};

void clear_checkpoint(sqlite3* db, const std::string& device) {
    Statement remove(db, "DELETE FROM checkpoints WHERE device_id=?");
    remove.bind(1, device);
    remove.step();
}

constexpr int app_id = 1414820451; // ASCII TTrc
constexpr int schema_version = 2;
} // namespace

Store::Store(const fs::path& database) : legacy_file_(database.parent_path() / L"segments.jsonl") {
    if (!database.parent_path().empty()) fs::create_directories(database.parent_path());
    const auto path = to_utf8(database.wstring());
    const auto rc = sqlite3_open_v2(path.c_str(), &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_PRIVATECACHE, nullptr);
    try {
        if (rc != SQLITE_OK) throw std::runtime_error("Cannot open local TimeTrace database");
        sqlite3_busy_timeout(db_, 5000);
        exec(db_, "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA secure_delete=ON;");
        migrate();
        exec(db_, "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL;");
    } catch (...) {
        sqlite3_close(db_);
        throw;
    }
}

Store::~Store() { sqlite3_close(db_); }

void Store::migrate() {
    Transaction transaction(db_);
    const auto id = scalar(db_, "PRAGMA application_id");
    auto version = scalar(db_, "PRAGMA user_version");
    if (version > schema_version || version < 0)
        throw std::runtime_error("Unsupported database schema version; original file preserved");
    if (version == 0) {
        if (id != 0 || scalar(db_, "SELECT COUNT(*) FROM sqlite_schema WHERE name NOT LIKE 'sqlite_%'") != 0)
            throw std::runtime_error("Refusing to initialize a non-TimeTrace database");
        exec(db_, R"sql(
            PRAGMA application_id=1414820451;
            CREATE TABLE activity_segments(
                segment_id TEXT NOT NULL CHECK(length(segment_id)>0),
                device_id TEXT NOT NULL CHECK(length(device_id)>0),
                app_id TEXT NOT NULL CHECK(length(app_id)>0),
                start_ms INTEGER NOT NULL CHECK(start_ms>=0),
                end_ms INTEGER NOT NULL CHECK(end_ms>start_ms),
                source TEXT NOT NULL CHECK(source IN ('windows_foreground_poll','android_usage_events')),
                confidence TEXT NOT NULL CHECK(confidence IN ('observed','estimated')),
                PRIMARY KEY(device_id,segment_id),
                UNIQUE(device_id,app_id,start_ms,end_ms)
            ) STRICT;
            CREATE INDEX by_time ON activity_segments(end_ms,start_ms);
            CREATE INDEX by_device_time ON activity_segments(device_id,end_ms,start_ms);
            CREATE INDEX by_app_time ON activity_segments(app_id,end_ms,start_ms);
            CREATE TABLE metadata(key TEXT PRIMARY KEY, value TEXT NOT NULL) STRICT;
            PRAGMA user_version=1;
        )sql");
        version = 1;
    } else if (id != app_id) {
        throw std::runtime_error("This is not a TimeTrace database");
    }
    if (version == 1) {
        exec(db_, R"sql(
            CREATE TABLE checkpoints(
                segment_id TEXT NOT NULL, device_id TEXT PRIMARY KEY, app_id TEXT NOT NULL,
                start_ms INTEGER NOT NULL CHECK(start_ms>=0),
                end_ms INTEGER NOT NULL CHECK(end_ms>start_ms),
                source TEXT NOT NULL, confidence TEXT NOT NULL
            ) STRICT;
            CREATE TABLE interval_aliases(
                segment_id TEXT NOT NULL, device_id TEXT NOT NULL, app_id TEXT NOT NULL,
                start_ms INTEGER NOT NULL, end_ms INTEGER NOT NULL,
                source TEXT NOT NULL, confidence TEXT NOT NULL,
                PRIMARY KEY(device_id,segment_id),
                FOREIGN KEY(device_id,app_id,start_ms,end_ms)
                    REFERENCES activity_segments(device_id,app_id,start_ms,end_ms) ON DELETE CASCADE
            ) STRICT;
            CREATE TABLE preferences(
                id INTEGER PRIMARY KEY CHECK(id=1),
                idle_seconds INTEGER NOT NULL CHECK(idle_seconds BETWEEN 5 AND 86400),
                offset_minutes INTEGER NOT NULL CHECK(offset_minutes BETWEEN -840 AND 840)
            ) STRICT;
            INSERT INTO preferences VALUES(1,120,480);
            CREATE TABLE exclusions(app_id TEXT PRIMARY KEY CHECK(length(app_id)>0)) STRICT;
            PRAGMA user_version=2;
        )sql");
    }
    transaction.commit();
}

InsertResult Store::insert(const Record& row) {
    Transaction transaction(db_);
    const auto result = Inserter(db_).run(row);
    transaction.commit();
    return result;
}

ImportResult Store::import_locked(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read JSONL input");
    ImportResult result;
    Inserter writer(db_);
    std::size_t line_no = 0;
    std::string line;
    bool oversize = false;
    auto process = [&] {
        ++line_no;
        if (line_no == 1 && line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        if (!oversize && line.find_first_not_of(" \t\r") == std::string::npos) return;
        const auto row = oversize ? std::optional<Record>{} : parse_record(line);
        if (!row) ++result.invalid;
        else {
            const auto status = writer.run(*row);
            if (status != InsertResult::conflict) {
                if (status == InsertResult::inserted) ++result.inserted;
                else ++result.duplicate;
                result.latest_end = std::max(result.latest_end, row->end_ms);
                return;
            }
            ++result.conflicts;
        }
        if (result.problem_lines.size() < 10) result.problem_lines.push_back(line_no);
    };
    std::array<char, 65536> buffer{};
    while (input) {
        input.read(buffer.data(), buffer.size());
        const std::string_view chunk(buffer.data(), static_cast<std::size_t>(input.gcount()));
        std::size_t pos = 0;
        while (pos < chunk.size()) {
            const auto end = chunk.find('\n', pos);
            const auto part = chunk.substr(pos, end == chunk.npos ? chunk.npos : end - pos);
            if (line.size() + part.size() > 1'048'576) oversize = true;
            if (!oversize) line.append(part);
            if (end == chunk.npos) break;
            process();
            line.clear();
            oversize = false;
            pos = end + 1;
        }
    }
    if (input.bad() || !input.eof()) throw std::runtime_error("Interrupted JSONL read; import rolled back");
    if (!line.empty() || oversize) process();
    return result;
}

ImportResult Store::import_jsonl(const fs::path& file) {
    Transaction transaction(db_);
    auto result = import_locked(file);
    // A manual import of the old collector file counts as migration too. Otherwise
    // deleting a device before the first recording would bring its rows back.
    std::error_code ignored;
    if (fs::equivalent(file, legacy_file_, ignored))
        exec(db_, "INSERT OR IGNORE INTO metadata VALUES('legacy_jsonl_imported','1')");
    transaction.commit();
    return result;
}

std::optional<ImportResult> Store::migrate_legacy(const fs::path& file) {
    if (!fs::exists(file)) return {};
    Transaction transaction(db_);
    if (scalar(db_, "SELECT COUNT(*) FROM metadata WHERE key='legacy_jsonl_imported'") != 0) {
        transaction.commit();
        return {};
    }
    auto result = import_locked(file);
    exec(db_, "INSERT INTO metadata VALUES('legacy_jsonl_imported','1')");
    transaction.commit();
    return result;
}

std::vector<Record> Store::query(const Query& q) const {
    if (q.end <= q.begin) throw std::invalid_argument("Invalid time range");
    std::string sql = "SELECT segment_id,device_id,app_id,start_ms,end_ms,source,confidence "
                      "FROM activity_segments WHERE end_ms>? AND start_ms<?";
    if (!q.device.empty()) sql += " AND device_id=?";
    if (!q.app.empty()) sql += " AND app_id=?";
    sql += " ORDER BY start_ms,end_ms,device_id,segment_id";
    Statement statement(db_, sql.c_str());
    statement.bind(1, q.begin);
    statement.bind(2, q.end);
    int i = 3;
    if (!q.device.empty()) statement.bind(i++, q.device);
    if (!q.app.empty()) statement.bind(i, q.app);
    std::vector<Record> result;
    while (statement.step()) result.push_back(statement.row());
    return result;
}

std::vector<std::string> Store::devices() const {
    // A crash in the first interval can leave only a checkpoint. It must still
    // be possible to delete that device without starting another recording.
    Statement statement(db_, "SELECT device_id FROM activity_segments "
                             "UNION SELECT device_id FROM checkpoints ORDER BY device_id");
    std::vector<std::string> result;
    while (statement.step()) result.push_back(statement.text(0));
    return result;
}

bool Store::has_checkpoint(const std::string& device) const {
    if (device.empty()) return scalar(db_, "SELECT EXISTS(SELECT 1 FROM checkpoints)") != 0;
    Statement pending(db_, "SELECT 1 FROM checkpoints WHERE device_id=?");
    pending.bind(1, device);
    return pending.step();
}

bool Store::is_android(const std::string& device) const {
    Statement source(db_, "SELECT source FROM activity_segments WHERE device_id=? ORDER BY end_ms DESC LIMIT 1");
    source.bind(1, device);
    return source.step() && source.text(0) == "android_usage_events";
}

Millis Store::count(const std::string& device) const {
    if (device.empty()) return scalar(db_, "SELECT COUNT(*) FROM activity_segments");
    Statement total(db_, "SELECT COUNT(*) FROM activity_segments WHERE device_id=?");
    total.bind(1, device);
    if (!total.step()) throw std::runtime_error("Cannot read record count");
    return total.number(0);
}

std::size_t Store::erase_device(const std::string& device) {
    if (device.empty()) throw std::invalid_argument("Choose one device to erase");
    Transaction transaction(db_);
    clear_checkpoint(db_, device);
    Statement erase(db_, "DELETE FROM activity_segments WHERE device_id=?");
    erase.bind(1, device);
    erase.step();
    const auto removed = sqlite3_changes64(db_);
    transaction.commit();
    return static_cast<std::size_t>(removed);
}

Preferences Store::preferences() const {
    Statement settings(db_, "SELECT idle_seconds,offset_minutes FROM preferences WHERE id=1");
    if (!settings.step()) throw std::runtime_error("Missing local preferences");
    Preferences result;
    result.idle_seconds = static_cast<int>(settings.number(0));
    result.offset_minutes = static_cast<int>(settings.number(1));
    Statement excluded(db_, "SELECT app_id FROM exclusions");
    while (excluded.step()) result.exclusions.insert(excluded.text(0));
    return result;
}

void Store::set_preferences(const Preferences& prefs) {
    if (prefs.idle_seconds < 5 || prefs.idle_seconds > 86400 ||
        prefs.offset_minutes < -840 || prefs.offset_minutes > 840)
        throw std::invalid_argument("Idle threshold or timezone out of range");
    Transaction transaction(db_);
    Statement update(db_, "UPDATE preferences SET idle_seconds=?,offset_minutes=? WHERE id=1");
    update.bind(1, prefs.idle_seconds);
    update.bind(2, prefs.offset_minutes);
    update.step();
    exec(db_, "DELETE FROM exclusions");
    Statement insert(db_, "INSERT INTO exclusions VALUES(?)");
    for (const auto& rule : prefs.exclusions) {
        if (!rule.starts_with("windows:") || rule.size() <= 8 || rule.size() > 1024 ||
            rule.find_first_of("/\\\r\n") != std::string::npos || rule.find('\0') != std::string::npos)
            throw std::invalid_argument("Use executable filenames for exclusions");
        (void)from_utf8(rule);
        insert.reset();
        insert.bind(1, rule);
        insert.step();
    }
    transaction.commit();
}

void Store::checkpoint(const Record& row) {
    if (!valid_record(row)) throw std::invalid_argument("Invalid checkpoint");
    Statement checkpoint(db_, "INSERT INTO checkpoints VALUES(?,?,?,?,?,?,?) "
                              "ON CONFLICT(device_id) DO UPDATE SET segment_id=excluded.segment_id,"
                              "app_id=excluded.app_id,start_ms=excluded.start_ms,end_ms=excluded.end_ms,"
                              "source=excluded.source,confidence=excluded.confidence");
    checkpoint.bind_row(row);
    checkpoint.step();
}

void Store::finish(const Record& row) {
    Transaction transaction(db_);
    if (Inserter(db_).run(row) == InsertResult::conflict)
        throw std::runtime_error("Conflicting segment identifier; checkpoint preserved");
    clear_checkpoint(db_, row.device_id);
    transaction.commit();
}

bool Store::recover(const std::string& device) {
    Transaction transaction(db_);
    std::optional<Record> pending;
    {
        Statement load(db_, "SELECT segment_id,device_id,app_id,start_ms,end_ms,source,confidence "
                            "FROM checkpoints WHERE device_id=?");
        load.bind(1, device);
        if (!load.step()) return false;
        pending = load.row();
    }
    if (Inserter(db_).run(*pending) == InsertResult::conflict)
        throw std::runtime_error("Checkpoint conflicts with stored activity");
    clear_checkpoint(db_, device);
    transaction.commit();
    return true;
}

} // namespace timetrace
