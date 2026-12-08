// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::island -- the generator WA.exe 3.8.1 runs for a PNG map, and
// the step that hands it the picture. Public so both can be checked against
// WA.exe on their own; build_land_file (land_builder.hh) is the front door.
//
// What the island generator does:
//   1. a palette registry for indices 1..255, then the picture's wrap: the
//      map's palette entries 1..count into the registry, entry `count`
//      included (black, past the PNG's palette), into a 256-byte table;
//   2. the art: the picture's pixels through that table (pixel 0 and pixels
//      past `count` become 0);
//   3. the theme with style 4: from the theme's Level.dir soil.img and
//      grass.img (or a blank 256 x 256 soil and a 136 x 16 grass whose only
//      pixel is index 1 at (128, 0), when the quota is 0 and the registry
//      holds more than 65 colours), and with a quota the three bridge
//      pictures; no texture, no objects;
//   4. the generator's run: both masks from the art (set where the art is
//      not 0), the 8 x 8 cell grid, the generator's random state set to the
//      object seed, the spawn search: surface points up to the limit, then,
//      while short of both the limit and the quota, girder points carved
//      into the land; then sorted by x;
//   5. the writer with the border flag clamped to 0..1 and the quota as the
//      header's theme art flag.
// data\landgen.svg, which the generator also writes, is not produced.
//
// A named map gives the island no palette: the wrap then reads the picture
// from its .img file (no alignment), its colours straight into the
// registry, and style 5 builds only the collision mask from the art, the
// second mask staying clear.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace wh::assets {

// The registry range the island gives its registry.
inline constexpr std::uint8_t ISLAND_REGISTRY_FIRST = 1;
inline constexpr std::uint8_t ISLAND_REGISTRY_LAST = 255;

// The wrap's table: table[v] is the registry index of palette entry v for
// v = 1..palette_count, 0 elsewhere. Entries from palette_count on are
// black, as in the map editor's palette WA.exe copies. A full registry
// gives 0xFF (full_registry_index). Requires palette_count < 256.
[[nodiscard]] std::array<std::uint8_t, 256> register_map_palette(const MapPicture& picture, PaletteRegistry& registry);

// The island's settings past the picture, as the game passes them.
struct IslandRequest {
    std::string theme_directory;  // its Level.dir is the archive the build gets; written into land.dat
    std::string water_directory;  // written into land.dat only
    std::int32_t water_percent = 0;
    std::uint32_t object_seed = 0;  // the map header's seed
    std::int32_t border = 0;        // the map header's cavern flag; clamped to 0..1
    std::int32_t spawn_limit = BASE_SPAWN_LIMIT;
    std::uint16_t spawn_quota = DEFAULT_SPAWN_QUOTA;

    friend bool operator==(const IslandRequest&, const IslandRequest&) = default;
};

// The island: the land.dat bytes for a PNG map's picture.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_island(const MapPicture& picture,
                                                                                      const IslandRequest& request,
                                                                                      const DirArchive& level);

// The island of style 5 for a named map: the land.dat bytes for the .img
// file `picture`.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_named_island(
    std::span<const std::uint8_t> picture, const IslandRequest& request, const DirArchive& level);

}  // namespace wh::assets
