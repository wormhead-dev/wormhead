// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/registry.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <optional>
#include <string>
#include <string_view>

// NOLINTNEXTLINE(portability-restrict-system-includes): this library is the app's way into Windows
#include <windows.h>

namespace wh::windows {

std::optional<std::wstring> user_registry_text(std::wstring_view key, std::wstring_view value) {
    // The API takes null-terminated names.
    const std::wstring key_name(key);
    const std::wstring value_name(value);
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key_name.c_str(), value_name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr,
                     &bytes) != ERROR_SUCCESS ||
        bytes < sizeof(wchar_t)) {
        return std::nullopt;
    }

    std::wstring units(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, key_name.c_str(), value_name.c_str(), RRF_RT_REG_SZ, nullptr, units.data(),
                     &bytes) != ERROR_SUCCESS ||
        bytes < sizeof(wchar_t)) {
        return std::nullopt;
    }

    // The size counts the closing null.
    units.resize((bytes / sizeof(wchar_t)) - 1);
    return units;
}

}  // namespace wh::windows
