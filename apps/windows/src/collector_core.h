#pragma once

#include <cstdint>
#include <string>
#include <utility>

namespace timetrace {

struct Interval {
    std::string app;
    std::int64_t start;
    std::int64_t end;
};

// The last observed sample is the only safe boundary after sleep, a clock jump,
// or a long stall. Never extend a segment through an unobserved gap.
class Collector {
public:
    static constexpr std::int64_t checkpoint_ms = 30'000;
    static constexpr std::int64_t max_gap_ms = 5'000;

    template<class Sink>
    void sample(std::int64_t now, std::string next, Sink&& write) {
        if (now < 0) {
            now = 0;
            next.clear();
        }
        const bool gap = now < last_ || now - last_ > max_gap_ms;
        if (gap || next != current_ || now - start_ >= checkpoint_ms) {
            const auto end = gap ? last_ : now;
            if (!current_.empty() && end > start_) write(Interval{current_, start_, end});
            current_ = std::move(next);
            start_ = now;
        }
        last_ = now;
    }

private:
    std::string current_;
    std::int64_t start_ = 0;
    std::int64_t last_ = 0;
};

inline std::string json_escape(const std::string& input) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 12);
    for (unsigned char c : input) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 0x0f];
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

inline std::string json_line(const std::string& id, const std::string& device,
                             const Interval& interval) {
    return "{\"segment_id\":\"" + json_escape(id) +
           "\",\"device_id\":\"" + json_escape(device) +
           "\",\"app_id\":\"" + json_escape(interval.app) +
           "\",\"start_ms\":" + std::to_string(interval.start) +
           ",\"end_ms\":" + std::to_string(interval.end) +
           ",\"source\":\"windows_foreground_poll\",\"confidence\":\"observed\"}\n";
}

} // namespace timetrace
