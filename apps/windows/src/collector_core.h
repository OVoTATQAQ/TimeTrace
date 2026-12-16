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

    [[nodiscard]] Interval active() const { return {current_, start_, last_}; }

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

} // namespace timetrace
