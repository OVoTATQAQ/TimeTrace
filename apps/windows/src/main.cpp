#include "capture.h"

#include <windows.h>

#include <atomic>
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <set>
#include <string_view>
#include <thread>

using namespace timetrace;

namespace {
std::atomic_bool running{true};

BOOL WINAPI console_handler(DWORD signal) {
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) return FALSE;
    running.store(false);
    return TRUE;
}

constexpr auto help = R"(TimeTrace - local Windows activity
  timetrace-collector [collect] [--data-dir DIR]
  timetrace-collector import INPUT.jsonl [--data-dir DIR]
  timetrace-collector report [filters] [--data-dir DIR]
  timetrace-collector export OUTPUT.jsonl|OUTPUT.csv [filters] [--data-dir DIR]

Filters: --date YYYY-MM-DD [--tz-offset +08:00] OR --from-ms N --to-ms N
         --app windows:Editor.exe --device ID
Report clips to the selected time range. Export keeps whole intersecting records.
Outputs are never overwritten. Only collect starts foreground recording (Ctrl+C stops).
)";

Millis parse_number(std::string_view value) {
    Millis result = 0;
    const auto end = value.data() + value.size();
    const auto [pos, error] = std::from_chars(value.data(), end, result);
    if (error != std::errc{} || pos != end || result < 0) throw std::invalid_argument("Expected a non-negative integer");
    return result;
}

int offset(const std::string& value) {
    if (value == "Z") return 0;
    if (value.size() != 6 || (value[0] != '+' && value[0] != '-') || value[3] != ':')
        throw std::invalid_argument("Expected +HH:MM, -HH:MM or Z");
    auto h = parse_number(value.substr(1, 2)), m = parse_number(value.substr(4, 2));
    if (h > 14 || m > 59 || h * 60 + m > 840) throw std::invalid_argument("Invalid offset");
    return static_cast<int>(h * 60 + m) * (value[0] == '-' ? -1 : 1);
}

void report_import(const ImportResult& result) {
    std::cerr << "Inserted " << result.inserted << ", duplicates " << result.duplicate
              << ", invalid " << result.invalid << ", conflicts " << result.conflicts << '\n';
    if (!result.problem_lines.empty()) {
        std::cerr << "Check input lines:";
        for (auto number : result.problem_lines) std::cerr << ' ' << number;
        std::cerr << '\n';
    }
}

struct Options {
    std::string command = "collect";
    fs::path folder, file;
    Query query;
    Format format = Format::jsonl;
};

Options parse_options(int argc, wchar_t** argv) {
    Options options;
    int i = 1;
    if (i < argc && !std::wstring_view(argv[i]).starts_with(L"--")) options.command = to_utf8(argv[i++]);
    if (options.command == "export" || options.command == "import") {
        if (i == argc || std::wstring_view(argv[i]).starts_with(L"--"))
            throw std::invalid_argument("Missing import or export path");
        options.file = argv[i++];
        if (options.command == "export") {
            if (options.file.extension() == L".csv") options.format = Format::csv;
            else if (options.file.extension() != L".jsonl")
                throw std::invalid_argument("Export to a new .jsonl or .csv file");
        }
    } else if (options.command != "report" && options.command != "collect") {
        throw std::invalid_argument("Unknown command. Use --help");
    }
    std::string date;
    int zone = 480;
    std::set<std::string> seen;
    for (; i < argc; ++i) {
        const auto key = to_utf8(argv[i]);
        if (++i >= argc || !seen.insert(key).second || !*argv[i]) throw std::invalid_argument("Missing or duplicate option");
        if (key == "--data-dir") {
            options.folder = argv[i];
            continue;
        }
        if (options.command != "report" && options.command != "export")
            throw std::invalid_argument("Filters apply only to report and export");
        const auto value = to_utf8(argv[i]);
        if (key == "--date") date = value;
        else if (key == "--tz-offset") zone = offset(value);
        else if (key == "--app") options.query.app = value;
        else if (key == "--device") options.query.device = value;
        else if (key == "--from-ms") options.query.begin = parse_number(value);
        else if (key == "--to-ms") options.query.end = parse_number(value);
        else throw std::invalid_argument("Unknown option. Use --help");
    }
    if (options.folder.empty()) options.folder = default_folder();
    if (!date.empty()) {
        if (seen.contains("--from-ms") || seen.contains("--to-ms") ||
            date.size() != 10 || date[4] != '-' || date[7] != '-') throw std::invalid_argument("Use a date or a range");
        const auto day = calendar_day(static_cast<int>(parse_number(date.substr(0, 4))),
                                      static_cast<unsigned>(parse_number(date.substr(5, 2))),
                                      static_cast<unsigned>(parse_number(date.substr(8, 2))), zone);
        options.query.begin = day.begin;
        options.query.end = day.end;
    } else if (seen.contains("--tz-offset")) throw std::invalid_argument("Use --tz-offset with --date");
    if (options.query.begin >= options.query.end) throw std::invalid_argument("Invalid time range");
    return options;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
            std::cout << help;
            return 0;
        }
        const auto args = parse_options(argc, argv);
        const auto db = args.folder / L"timetrace.sqlite3";
        if (args.command == "import" && !fs::is_regular_file(args.file))
            throw std::invalid_argument("Input file is unavailable");
        if ((args.command == "report" || args.command == "export") && !fs::exists(db))
            throw std::runtime_error("No database found. Import records or start collection first");
        Store store(db);
        if (args.command == "import") {
            const auto result = store.import_jsonl(args.file);
            report_import(result);
            return result.invalid || result.conflicts ? 2 : 0;
        }
        if (args.command == "report" || args.command == "export") {
            const auto rows = store.query(args.query);
            if (args.command == "report") {
                std::cout << summary_json(summarize(rows, args.query), rows.size()) << '\n';
            } else {
                export_records(args.file, rows, args.format);
                std::cout << "Exported " << rows.size() << " records.\n";
            }
            return 0;
        }

        if (!SetConsoleCtrlHandler(console_handler, TRUE)) throw std::runtime_error("Cannot install Ctrl+C handler");
        Capture capture(store, args.folder);
        if (const auto imported = store.migrate_legacy(args.folder / L"segments.jsonl")) report_import(*imported);
        if (capture.recovered()) std::cout << "Recovered the last observed checkpoint.\n";
        std::cout << "TimeTrace recording foreground application names and times.\n"
                  << "Local SQLite: " << to_utf8(db.wstring()) << "\nPress Ctrl+C to stop.\n" << std::flush;
        while (running.load()) {
            capture.poll();
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        capture.pause();
        std::cout << "Stopped.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "TimeTrace: " << error.what() << '\n';
        return 1;
    }
}
