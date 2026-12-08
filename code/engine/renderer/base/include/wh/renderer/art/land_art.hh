// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's landscape art, as the game loads it for a match:
// - land.dat's art, with its colours in the landscape's bank and the rows
//   under the water cleared;
// - the theme's soil.img and grass.img (its fill colour) when the land asks
//   for them or the bank has room;
// - otherwise a blank tile, with the UI's fill and the secondary table's
//   edge.
// It leaves out the secondary (GfxC) recolour layers, which only old logic
// versions build.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace wh::renderer {

struct LandArt {
    assets::Land land{};  // the art and the masks, cleared under the water
    // The landscape's level-art flag: soil.img is the processed art.
    bool level_art = false;
    // The 256 by 256 tile the land's edits draw from (the processed art):
    // soil.img, or a blank tile.
    assets::Image tile{};
    std::int32_t fill_index = 0;  // grass.img's pixel (128, 0), or the UI's fill
    std::int32_t edge_index = 0;  // 0, or the secondary table's edge
    // The indestructible border's two stripe colours in the art, as the game
    // passes them: two of the UI's entries. build_match_art sets them once the
    // UI table is made.
    std::array<std::int32_t, 2> border_colours{};
};

enum class LandArtError : std::uint8_t {
    LAND_UNREADABLE,   // land.dat does not read (wh::assets::read_land)
    SOIL_MISSING,      // the level art is wanted and soil.img or grass.img is missing or does not read
    LEVEL_ARCHIVE_MISSING,  // the level art is wanted and there is no Level.dir
};

struct LandArtSettings {
    std::int32_t ui_fill = 0;  // UI entry 7
    std::int32_t secondary_edge = 0;
    // wh::sim's VersionCompatFlags: the tile's empty pixels become 0xFB.
    bool local_build_560_to_1130 = false;
};

// The landscape's art: land.dat into `bank` (the landscape's), then the level
// art from `level` into it when land.dat's theme flag is set or the bank has
// used 64 indices or fewer.
[[nodiscard]] std::expected<LandArt, LandArtError> load_land_art(std::span<const std::uint8_t> land_dat,
                                                                 const assets::DirArchive* level,
                                                                 assets::PaletteRegistry& bank,
                                                                 const LandArtSettings& settings);

}  // namespace wh::renderer
