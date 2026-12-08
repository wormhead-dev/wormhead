// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::load_game_data -- the game data the simulation reads, from the
// game's files: each sprite's animation timing (wh::assets::match_glyph_timings)
// and the collision shapes (wh::sim::setup::build_collision_shapes).
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sim/setup/game_data.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace wh::match_setup {

// The primary Gfx archive the match opens. WA.exe tries the three in turn:
// Gfx.dir first when nothing is displayed, else Gfx0.dir or Gfx1.dir first as
// the local display setting picks. They hold the same
// records and give the same timings and shapes; only the colours differ.
enum class GfxArchive : std::uint8_t {
    GFX0,  // DATA\Gfx\Gfx0.dir
    GFX1,  // DATA\Gfx\Gfx1.dir
    GFX,   // DATA\Gfx\Gfx.dir
};

[[nodiscard]] constexpr std::string_view gfx_archive_path(GfxArchive archive) {
    if (archive == GfxArchive::GFX0) {
        return "DATA\\Gfx\\Gfx0.dir";
    }

    if (archive == GfxArchive::GFX1) {
        return "DATA\\Gfx\\Gfx1.dir";
    }

    return "DATA\\Gfx\\Gfx.dir";
}

inline constexpr std::string_view WATER_ARCHIVE_PATH = "DATA\\Gfx\\Water.dir";

enum class GameDataError : std::uint8_t {
    ARCHIVE_MISSING,     // a Gfx or water archive is missing or does not open
    SPRITE_UNREADABLE,   // a sprite a table registers does not read
    MASKS_UNREADABLE,    // masks.img or an aim arrow does not read
    TARGETS_UNREADABLE,  // stopsign.img or a girder picture does not read
};

// The .dir archive at `relative` in `folder`, or nothing when it is missing
// or does not open.
[[nodiscard]] std::optional<assets::DirArchive> open_archive(const filesystem::GameFolder& folder,
                                                             std::string_view relative);

// `level_directory` is the landscape's theme directory as land.dat records it
// ("Data\Level\Snow") when the landscape takes its art from that theme
// (land.dat's level-art flag, or art of 0x40 colours or fewer), and empty
// otherwise.
[[nodiscard]] std::expected<sim::setup::GameData, GameDataError> load_game_data(const filesystem::GameFolder& folder,
                                                                                GfxArchive archive,
                                                                                std::string_view level_directory,
                                                                                std::int32_t settings_version);

}  // namespace wh::match_setup
