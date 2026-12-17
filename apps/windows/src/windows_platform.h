#pragma once

#include "storage.h"

#include <stdexcept>
#include <string_view>

namespace timetrace {

[[nodiscard]] std::string to_utf8(std::wstring_view wide);
[[nodiscard]] std::wstring from_utf8(std::string_view text);
[[nodiscard]] std::string make_guid();
[[nodiscard]] fs::path default_folder();
[[nodiscard]] std::string device_id(const fs::path& folder);
[[nodiscard]] Millis utc_ms();
[[nodiscard]] bool excluded(const std::string& app, const Preferences& preferences);
[[nodiscard]] std::string foreground_app(const Preferences& preferences);

// Shared by the console and GUI so only one can record in this session.
class CollectorBusy final : public std::runtime_error {
public:
    CollectorBusy() : std::runtime_error("Another TimeTrace collector is already active") {}
};

class CollectorLock {
public:
    CollectorLock();
    ~CollectorLock();
    CollectorLock(const CollectorLock&) = delete;
    CollectorLock& operator=(const CollectorLock&) = delete;
private:
    void* handle_ = nullptr;
};

} // namespace timetrace
