#pragma once

#include "collector_core.h"
#include "storage.h"
#include "windows_platform.h"

namespace timetrace {

// Create only after the user starts recording. A recovered segment ends at the
// last committed checkpoint, never at the time the process came back.
class Capture {
public:
    Capture(Store& store, const fs::path& folder);
    void sample(Millis now, std::string app);
    void poll();
    void pause();
    [[nodiscard]] std::optional<Record> active() const;
    [[nodiscard]] const std::string& device() const { return device_; }
    [[nodiscard]] bool recovered() const { return recovered_; }
    void apply(const Preferences& preferences);

private:
    Store& store_;
    CollectorLock lock_;
    std::string device_;
    Preferences preferences_;
    bool recovered_;
    Collector collector_;
    Millis last_checkpoint_ = 0;
    std::string id_;
};

} // namespace timetrace
