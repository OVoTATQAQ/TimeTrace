#include "collector_core.h"

#include <iostream>
#include <stdexcept>
#include <vector>

using namespace timetrace;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() {
    Collector recorder;
    std::vector<Interval> rows;
    auto tick = [&](std::int64_t at, const std::string& app) {
        recorder.sample(at, app, [&](Interval row) { rows.push_back(std::move(row)); });
    };
    tick(0, "A");
    tick(1000, "B");
    tick(2000, "A");
    tick(3000, "");
    tick(4000, "");
    check(rows.size() == 3 && rows[0].app == "A" && rows[0].end == 1000 &&
          rows[1].app == "B" && rows[1].start == 1000 && rows[1].end == 2000 &&
          rows[2].app == "A" && rows[2].end == 3000, "application switch and idle");

    for (int i = 5; i <= 35; ++i) tick(i * 1000, "A");
    check(rows.size() == 4 && rows[3].start == 5000 && rows[3].end == 35000, "checkpoint");
    tick(36000, "A");
    tick(300000, "A");
    tick(301000, "A");
    tick(50000, "B");
    tick(50000, "B");
    tick(51000, "");
    check(rows.size() == 7 && rows[4].end == 36000 && rows[5].start == 300000 &&
          rows[5].end == 301000 && rows[6].start == 50000 && rows[6].end == 51000,
          "no time inferred across sleep, clock reset or duplicate ticks");
    for (const auto& row : rows) check(row.end > row.start, "positive interval");

    const auto json = json_line("test", "device", {"windows:应用\\\"\t.exe", 0, 100});
    check(json == "{\"segment_id\":\"test\",\"device_id\":\"device\","
                  "\"app_id\":\"windows:应用\\\\\\\"\\u0009.exe\",\"start_ms\":0,"
                  "\"end_ms\":100,\"source\":\"windows_foreground_poll\","
                  "\"confidence\":\"observed\"}\n", "v1 JSON escaping");
    std::cout << "Collector tests passed\n";
}
