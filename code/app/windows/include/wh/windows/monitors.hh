// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>

// Windows only: wh-app-windows is built on Windows alone.
namespace wh::windows {

// The device path Windows gives the monitor `monitor`, an HMONITOR, shows
// on, in UTF-8, as \\?\DISPLAY#GSM5B7F#5&1a2b3c4&0&UID4353#{...}: the maker
// and the model the monitor tells, and the port it is on, so the same from
// one start of Windows to the next while it stays on that port. A screen
// shown on two monitors at once gives the first's. None for no monitor, or
// where Windows doesn't say.
[[nodiscard]] std::optional<std::string> monitor_path(void* monitor);

}  // namespace wh::windows
