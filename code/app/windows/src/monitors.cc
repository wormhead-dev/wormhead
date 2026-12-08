// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/monitors.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <cstddef>
#include <cwchar>
#include <optional>
#include <string>
#include <vector>

// NOLINTNEXTLINE(portability-restrict-system-includes): this library is the app's way into Windows
#include <windows.h>

namespace wh::windows {

namespace {

// `text`, null-terminated UTF-16, in UTF-8; none when it is empty or not
// whole UTF-16.
std::optional<std::string> utf8(const wchar_t* text) {
    // The sizes count the closing null.
    const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) {
        return std::nullopt;
    }

    std::string converted(static_cast<std::size_t>(bytes), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, converted.data(), bytes, nullptr, nullptr) !=
        bytes) {
        return std::nullopt;
    }

    converted.pop_back();
    return converted;
}

// The paths Windows shows its screens on now, each from a screen to a
// monitor; none when it doesn't say.
std::vector<DISPLAYCONFIG_PATH_INFO> shown_paths() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result = ERROR_INSUFFICIENT_BUFFER;
    // A monitor plugged in between the two calls needs room the first didn't
    // count: then they are made again.
    while (result == ERROR_INSUFFICIENT_BUFFER) {
        UINT32 path_count = 0;
        UINT32 mode_count = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
            return {};
        }

        paths.resize(path_count);
        modes.resize(mode_count);
        result =
            QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        paths.resize(path_count);
    }

    if (result != ERROR_SUCCESS) {
        return {};
    }

    return paths;
}

// Whether `path` starts from the screen Windows names `screen`, as
// \\.\DISPLAY1.
bool shows(const DISPLAYCONFIG_PATH_INFO& path, const wchar_t* screen) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
    source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    source.header.size = static_cast<UINT32>(sizeof(source));
    source.header.adapterId = path.sourceInfo.adapterId;
    source.header.id = path.sourceInfo.id;
    return DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
           std::wcscmp(source.viewGdiDeviceName, screen) == 0;
}

// The device path of the monitor `path` ends on; none when Windows doesn't
// say.
std::optional<std::string> device_path(const DISPLAYCONFIG_PATH_INFO& path) {
    DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
    target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    target.header.size = static_cast<UINT32>(sizeof(target));
    target.header.adapterId = path.targetInfo.adapterId;
    target.header.id = path.targetInfo.id;
    if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) {
        return std::nullopt;
    }

    return utf8(target.monitorDevicePath);
}

}  // namespace

std::optional<std::string> monitor_path(void* monitor) {
    MONITORINFOEXW info{};
    info.cbSize = static_cast<DWORD>(sizeof(info));
    if (monitor == nullptr || GetMonitorInfoW(static_cast<HMONITOR>(monitor), &info) == 0) {
        return std::nullopt;
    }

    for (const DISPLAYCONFIG_PATH_INFO& path : shown_paths()) {
        if (!shows(path, info.szDevice)) {
            continue;
        }

        if (std::optional<std::string> found = device_path(path)) {
            return found;
        }
    }

    return std::nullopt;
}

}  // namespace wh::windows
