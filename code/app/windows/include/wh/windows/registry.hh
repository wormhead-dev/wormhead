// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>
#include <string_view>

// Windows only: wh-app-windows is built on Windows alone.
namespace wh::windows {

// The text `value` of the current user's registry `key`, as
// L"Software\\Valve\\Steam" and L"SteamPath".
[[nodiscard]] std::optional<std::wstring> user_registry_text(std::wstring_view key, std::wstring_view value);

}  // namespace wh::windows
