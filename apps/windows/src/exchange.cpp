#include "storage.h"
#include "windows_platform.h"

#include <windows.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace timetrace {
namespace {
using Json = nlohmann::json;

bool valid_text(const std::string& text) {
    if (text.empty() || text.size() > 1'048'576 || text.find('\0') != std::string::npos) return false;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                               static_cast<int>(text.size()), nullptr, 0) > 0;
}

Millis timestamp(const Json& value) {
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() && value.get<std::uint64_t>() >
         static_cast<std::uint64_t>(std::numeric_limits<Millis>::max()))) return -1;
    return value.get<Millis>();
}

std::string csv_cell(const std::string& value) {
    std::string out = "\"";
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first != std::string::npos && std::string("=+-@").find(value[first]) != std::string::npos)
        out += '\''; // Keep untrusted labels as text in spreadsheets.
    for (char c : value) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + '"';
}
} // namespace

bool valid_record(const Record& row) {
    return row.start_ms >= 0 && row.end_ms > row.start_ms &&
        valid_text(row.device_id) && valid_text(row.app_id) && valid_text(row.segment_id) &&
        (row.source == "windows_foreground_poll" || row.source == "android_usage_events") &&
        (row.confidence == "observed" || row.confidence == "estimated");
}

std::optional<Record> parse_record(const std::string& line) {
    if (line.size() > 1'048'576 || line.find('\0') != std::string::npos) return {};
    std::unordered_set<std::string> keys;
    const auto flat_object = [&keys](int depth, Json::parse_event_t event, const Json& value) {
        if (depth > 1 || (event == Json::parse_event_t::key &&
            (!keys.insert(value.get<std::string>()).second || keys.size() > 7)))
            throw std::invalid_argument("Expected a flat v1 object with unique fields");
        return true;
    };
    try {
        const auto obj = Json::parse(line, flat_object);
        if (!obj.is_object() || obj.size() != 7) return {};
        Record row{obj.at("segment_id").get<std::string>(), obj.at("device_id").get<std::string>(),
                   obj.at("app_id").get<std::string>(), timestamp(obj.at("start_ms")),
                   timestamp(obj.at("end_ms")), obj.at("source").get<std::string>(),
                   obj.at("confidence").get<std::string>()};
        if (valid_record(row)) return row;
    } catch (const Json::exception&) {
        return {};
    } catch (const std::invalid_argument&) {
        return {};
    }
    return {};
}

std::string serialize(const Record& row) {
    if (!valid_record(row)) throw std::invalid_argument("Cannot export invalid activity");
    return Json{{"segment_id", row.segment_id}, {"device_id", row.device_id},
                {"app_id", row.app_id}, {"start_ms", row.start_ms}, {"end_ms", row.end_ms},
                {"source", row.source}, {"confidence", row.confidence}}.dump();
}

std::string summary_json(const Summary& result, std::size_t count) {
    return Json{{"segments", count}, {"device_total_ms", result.device_total_ms},
                {"unique_ms", result.unique_ms}, {"overlap_ms", result.overlap_ms()},
                {"per_device_ms", result.per_device_ms}, {"per_app_ms", result.per_app_ms}}.dump(2);
}

void export_records(const fs::path& file, const std::vector<Record>& rows, Format format, bool replace) {
    if (file.empty() || file.filename().empty()) throw std::invalid_argument("Missing destination");
    if (!replace && fs::exists(file)) throw std::runtime_error("Export destination already exists");
    const auto temp = file.parent_path() / ("timetrace-" + make_guid() + ".tmp");
    try {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        if (format == Format::csv)
            out << "\xef\xbb\xbf" "segment_id,device_id,app_id,start_ms,end_ms,source,confidence\r\n";
        for (const auto& row : rows) {
            if (format == Format::jsonl) {
                out << serialize(row) << '\n';
            } else {
                out << csv_cell(row.segment_id) << ',' << csv_cell(row.device_id) << ','
                    << csv_cell(row.app_id) << ',' << row.start_ms << ',' << row.end_ms << ','
                    << csv_cell(row.source) << ',' << csv_cell(row.confidence) << "\r\n";
            }
        }
        out.close();
        const auto flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
        if (!MoveFileExW(temp.c_str(), file.c_str(), flags))
            throw std::runtime_error("Cannot publish export file");
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
}
} // namespace timetrace
