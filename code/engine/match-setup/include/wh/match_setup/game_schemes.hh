// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::game_builtin_schemes -- the built-in schemes of the
// player's game: its WA.exe's SCHEMES resources (wh::assets::BuiltinSchemes).
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>

#include <expected>
#include <string_view>

namespace wh::match_setup {

// The game's program, by its own name.
inline constexpr std::string_view GAME_PROGRAM_FILE = "WA.exe";

// The built-ins of the folder's WA.exe, or why they don't read: NO_PROGRAM
// when the folder has no WA.exe.
[[nodiscard]] std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure> game_builtin_schemes(
    const filesystem::GameFolder& folder);

}  // namespace wh::match_setup
