#include "storage.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace timetrace {
namespace {
using Spans = std::vector<std::pair<Millis, Millis>>;

Millis union_ms(Spans& spans) {
    std::sort(spans.begin(), spans.end());
    Millis right = 0, total = 0;
    for (const auto& [start, end] : spans) {
        if (end > right) {
            total += end - std::max(right, start);
            right = end;
        }
    }
    return total;
}
} // namespace

Summary summarize(const std::vector<Record>& rows, const Query& q) {
    if (q.end <= q.begin) throw std::invalid_argument("Invalid time range");
    std::map<std::string, Spans> devices, apps;
    Spans all;
    for (const auto& row : rows) {
        if ((!q.device.empty() && row.device_id != q.device) ||
            (!q.app.empty() && row.app_id != q.app)) continue;
        const auto start = std::max(row.start_ms, q.begin);
        const auto end = std::min(row.end_ms, q.end);
        if (start >= end) continue;
        all.emplace_back(start, end);
        devices[row.device_id].emplace_back(start, end);
        apps[row.app_id].emplace_back(start, end);
    }
    Summary result;
    result.unique_ms = union_ms(all);
    for (auto& [name, spans] : devices) {
        auto duration = union_ms(spans);
        if (duration > std::numeric_limits<Millis>::max() - result.device_total_ms)
            throw std::overflow_error("Cumulative duration exceeds the supported range");
        result.device_total_ms += duration;
        result.per_device_ms.emplace(name, duration);
    }
    for (auto& [name, spans] : apps) result.per_app_ms.emplace(name, union_ms(spans));
    return result;
}

Query calendar_day(int y, unsigned m, unsigned d, int offset_minutes) {
    using namespace std::chrono;
    if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31 ||
        offset_minutes < -840 || offset_minutes > 840)
        throw std::invalid_argument("Invalid date or UTC offset");
    const year_month_day date{year{y}, month{m}, day{d}};
    if (!date.ok()) throw std::invalid_argument("Invalid calendar date");
    const auto begin = duration_cast<milliseconds>(
        sys_days{date}.time_since_epoch() - minutes{offset_minutes}).count();
    return {begin, begin + 86'400'000, {}, {}};
}

} // namespace timetrace
