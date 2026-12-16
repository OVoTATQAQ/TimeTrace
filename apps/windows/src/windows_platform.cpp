#include "windows_platform.h"

#include <windows.h>
#include <objbase.h>
#include <wtsapi32.h>

#include <chrono>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace timetrace {

Millis utc_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string to_utf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int length = static_cast<int>(wide.size());
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length,
                                       nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    if (n <= 0 || WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length,
                                     out.data(), n, nullptr, nullptr) != n)
        throw std::invalid_argument("Invalid Unicode text");
    return out;
}

std::wstring from_utf8(std::string_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    if (n <= 0 || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length,
                                     out.data(), n) != n)
        throw std::invalid_argument("Invalid UTF-8 text");
    return out;
}

std::string make_guid() {
    GUID guid{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, 40))
        throw std::runtime_error("Could not create a random identifier");
    return to_utf8(std::wstring_view(text + 1, 36));
}

fs::path default_folder() {
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!length) throw std::runtime_error("LOCALAPPDATA is unavailable");
    std::vector<wchar_t> buffer(length);
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), length);
    if (!size || size >= length) throw std::runtime_error("Cannot locate LOCALAPPDATA");
    return fs::path(buffer.data()) / L"TimeTrace";
}

std::string device_id(const fs::path& folder) {
    fs::create_directories(folder);
    const auto file = folder / L"device_id.txt";
    if (fs::exists(file)) {
        std::ifstream stream(file);
        std::string id;
        if (std::getline(stream, id) && id.size() == 36) {
            GUID parsed{};
            const std::wstring value = L"{" + std::wstring(id.begin(), id.end()) + L"}";
            if (SUCCEEDED(CLSIDFromString(value.c_str(), &parsed))) return id;
        }
        throw std::runtime_error("Cannot read a valid device ID; preserve device_id.txt and check it");
    }
    const auto id = make_guid();
    const auto temp = folder / (id + ".tmp");
    try {
        std::ofstream stream(temp, std::ios::binary);
        stream.exceptions(std::ios::badbit | std::ios::failbit);
        stream << id << '\n';
        stream.close();
        if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot persist device ID");
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
    return id;
}

CollectorLock::CollectorLock() {
    handle_ = CreateMutexW(nullptr, FALSE, L"Local\\TimeTraceCollector");
    if (!handle_) throw std::runtime_error("Cannot create collector mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(handle_);
        handle_ = nullptr;
        throw std::runtime_error("Another TimeTrace collector is already active");
    }
}

CollectorLock::~CollectorLock() {
    if (handle_) CloseHandle(handle_);
}

bool excluded(const std::string& app, const Preferences& preferences) {
    if (preferences.exclusions.empty()) return false;
    const auto current = from_utf8(app);
    for (const auto& item : preferences.exclusions) {
        const auto rule = from_utf8(item);
        if (CompareStringOrdinal(current.c_str(), -1, rule.c_str(), -1, TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}

static bool unlocked_session() {
    LPWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION,
                                     WTSConnectState, &buffer, &bytes)) return false;
    const bool active = buffer && bytes >= sizeof(WTS_CONNECTSTATE_CLASS) &&
        *reinterpret_cast<WTS_CONNECTSTATE_CLASS*>(buffer) == WTSActive;
    WTSFreeMemory(buffer);
    if (!active) return false;
    // A locked or secure desktop must not be attributed to the last visible app.
    const auto input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!input) return false;
    wchar_t name[256]{}, ours[256]{};
    const bool same = GetUserObjectInformationW(input, UOI_NAME, name, sizeof(name), &bytes) &&
        GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, ours,
                                  sizeof(ours), &bytes) && std::wstring_view(name) == ours;
    CloseDesktop(input);
    return same;
}

std::string foreground_app(const Preferences& preferences) {
    LASTINPUTINFO input{};
    input.cbSize = sizeof(input);
    if (!GetLastInputInfo(&input) ||
        static_cast<DWORD>(GetTickCount() - input.dwTime) >=
            static_cast<DWORD>(preferences.idle_seconds) * 1000U || !unlocked_session()) return {};

    const HWND window = GetForegroundWindow();
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) || !pid) return {};
    std::vector<wchar_t> path(32768);
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    DWORD size = static_cast<DWORD>(path.size());
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path.data(), &size);
    CloseHandle(process);
    if (!ok || !size) return {};
    const auto name = fs::path(std::wstring(path.data(), size)).filename();
    if (name.empty()) return {};
    return "windows:" + to_utf8(name.wstring());
}

} // namespace timetrace
