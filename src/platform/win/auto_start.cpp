#include "auto_start.hpp"

#include <windows.h>

#include <algorithm>
#include <vector>

namespace wordlens::platform::win {
namespace {

constexpr const wchar_t* kRunKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kValueName = L"WordLens";

std::wstring currentExeCommand() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    return L"\"" + std::wstring(buf, n) + L"\"";
}

bool sameCommand(const std::wstring& a, const std::wstring& b) {
    auto norm = [](std::wstring s) {
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
            return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
        });
        return s;
    };
    return norm(a) == norm(b);
}

} // namespace

bool applyAutoStart(bool enabled) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    LONG hr = ERROR_SUCCESS;
    if (enabled) {
        const std::wstring cmd = currentExeCommand();
        if (cmd.empty()) {
            RegCloseKey(key);
            return false;
        }
        hr = RegSetValueExW(key, kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        hr = RegDeleteValueW(key, kValueName);
        if (hr == ERROR_FILE_NOT_FOUND) hr = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return hr == ERROR_SUCCESS;
}

bool isAutoStartEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[1024] = {};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    const LONG hr = RegQueryValueExW(key, kValueName, nullptr, &type,
                                     reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(key);
    if (hr != ERROR_SUCCESS || type != REG_SZ) return false;
    return sameCommand(std::wstring(buf, size / sizeof(wchar_t)), currentExeCommand());
}

} // namespace wordlens::platform::win
