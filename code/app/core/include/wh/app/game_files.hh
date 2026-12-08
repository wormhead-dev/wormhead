// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The game's graphics, which every match draws from, by WA's own path.
inline constexpr std::string_view GAME_GRAPHICS = "DATA\\Gfx\\Gfx.dir";

// Whether `folder` holds GAME_GRAPHICS, in any case, as WA's folder does.
[[nodiscard]] bool has_game_files(const std::filesystem::path& folder);

// What a folder holds of the game: its program, its graphics, whether the
// program's built-in schemes read, or why not, and how many recordings are in
// its User\Games. A folder is usable with the graphics and the built-ins:
// every match draws from the one and sets up from the other.
struct FolderCheck {
    bool program = false;
    bool graphics = false;
    std::expected<void, assets::BuiltinSchemesFailure> schemes =
        std::unexpected(assets::BuiltinSchemesFailure{.error = assets::BuiltinSchemesError::NO_PROGRAM});
    std::size_t recordings = 0;

    [[nodiscard]] bool usable() const { return graphics && schemes.has_value(); }

    friend bool operator==(const FolderCheck&, const FolderCheck&) = default;
};

[[nodiscard]] FolderCheck check_folder(const std::filesystem::path& folder);

// Why a game folder's built-in schemes don't read, as a sentence for the
// player ("The game folder has no WA.exe, ...").
[[nodiscard]] std::string unread_schemes_text(const assets::BuiltinSchemesFailure& failure);

// The first of Steam's installs of the game, under `steam_folders`, that
// holds the game's files.
[[nodiscard]] std::optional<std::filesystem::path> find_steam_game(
    std::span<const std::filesystem::path> steam_folders);

}  // namespace wh::app
