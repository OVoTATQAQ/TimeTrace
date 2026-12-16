#include "capture.h"

#include <utility>

namespace timetrace {

Capture::Capture(Store& store, const fs::path& folder)
    : store_(store), device_(device_id(folder)), preferences_(store.preferences()),
      recovered_(store.recover(device_)) {}

void Capture::sample(Millis now, std::string app) {
    if (!app.empty() && excluded(app, preferences_)) app.clear();
    collector_.sample(now, std::move(app), [&](const Interval& previous) {
        store_.finish({id_, device_, previous.app, previous.start, previous.end});
        id_.clear();
    });
    const auto open = collector_.active();
    if (open.app.empty()) {
        id_.clear();
        return;
    }
    if (id_.empty()) {
        id_ = make_guid();
        last_checkpoint_ = open.start;
    }
    if (open.end - last_checkpoint_ >= 5'000) {
        store_.checkpoint({id_, device_, open.app, open.start, open.end});
        last_checkpoint_ = open.end;
    }
}

void Capture::poll() {
    auto app = foreground_app(preferences_);
    sample(utc_ms(), std::move(app));
}

void Capture::pause() { sample(utc_ms(), {}); }

void Capture::apply(const Preferences& preferences) {
    pause();
    preferences_ = preferences;
}

std::optional<Record> Capture::active() const {
    const auto open = collector_.active();
    if (open.app.empty() || open.end <= open.start) return {};
    return Record{id_, device_, open.app, open.start, open.end};
}

} // namespace timetrace
