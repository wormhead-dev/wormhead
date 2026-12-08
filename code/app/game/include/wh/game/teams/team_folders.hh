// SPDX-License-Identifier: GPL-3.0-or-later
// The folders a team's files are in, in the game folder, as WA.exe's Team
// editor names them.
#pragma once

#include <format>
#include <string>
#include <string_view>

namespace wh::game {

inline constexpr std::string_view SPEECH_BANKS = "User\\Speech";
inline constexpr std::string_view FANFARES = "User\\Fanfare";
inline constexpr std::string_view OWN_GRAVES = "User\\Graves";
inline constexpr std::string_view OWN_FLAGS = "User\\Flags";
inline constexpr std::string_view DEFAULT_FLAGS = "User\\Flags\\Default";
// The installed data's folder, beside the game folder's own User, which the
// built-in speech banks and fanfares are under.
inline constexpr std::string_view DATA_ROOT = "Data";

// `path` in the installed data's for a built-in bank or fanfare, else in the
// game folder's own: "Data\User\Speech" or "User\Speech".
[[nodiscard]] inline std::string sound_path(std::string_view path, bool built_in) {
    return built_in ? std::format("{}\\{}", DATA_ROOT, path) : std::string(path);
}

}  // namespace wh::game
