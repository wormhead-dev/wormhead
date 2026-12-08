// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::random_terrain -- the generator WA.exe 3.8.1 runs for a
// generated map (a .thm of type 2) and for a replay's seeded map. Public so
// it can be checked against WA.exe on its own; build_land_file
// (land_builder.hh) is the front door.
//
// What the random terrain generator does:
//   1. the cavern flag clamped to 0..1, the variant to 0..3; a palette
//      registry for indices 1..255; a 1920 x 696 art, two masks and the
//      240 x 87 cell grid;
//   2. the theme with style 0: from the theme's Level.dir text.img,
//      soil.img, grass.img, the three bridge pictures and the objects
//      index.txt names, their colours into the registry in that order;
//   3. the generator's run: the complexity from the seed (its remainder and
//      quotient by 101), two scales from the next two random states, the
//      variant's outline subdivided and filled, the texture, the grass, both
//      masks from the art; then from the object seed the bridges (32 *
//      bridges percent / 100 of them) and, from the object seed again, the
//      objects (32 * objects percent / 100); the cell grid, and the spawn
//      search with a quota of 18;
//   4. the writer with the cavern flag as the border and 18 as the theme
//      art flag.
// data\landgen.svg, which the generator also writes, is not produced.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/ltri_picture.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

// The generator's map size and the spawn quota it always gets.
inline constexpr std::uint16_t RANDOM_TERRAIN_WIDTH = 1920;
inline constexpr std::uint16_t RANDOM_TERRAIN_HEIGHT = 696;
inline constexpr std::uint16_t RANDOM_TERRAIN_QUOTA = 18;
// The most outline points the game's random terrain takes.
inline constexpr std::size_t RANDOM_TERRAIN_OUTLINE_CAPACITY = 0x800;

// The random terrain's settings, as the game passes them.
struct TerrainRequest {
    std::string theme_directory;  // its Level.dir is the archive the build gets; written into land.dat
    std::string water_directory;  // written into land.dat only
    // The map's version tag (as the .thm gives it); below -1 the grass
    // keeps the rows grass.img has it at.
    std::int32_t edge = -1;
    std::int32_t water_percent = 0;
    std::uint32_t seed = 0;
    std::uint32_t object_seed = 0;
    std::int32_t cavern = 0;
    std::int32_t variant = 0;
    std::int32_t objects_percent = 0;
    std::int32_t bridges_percent = 0;
    std::int32_t spawn_limit = BASE_SPAWN_LIMIT;
    // This library's refusal point for the outline (OUTLINE_OVERFLOW): WA.exe's
    // buffer; a test lowers it to reach the refusal.
    std::size_t outline_capacity = RANDOM_TERRAIN_OUTLINE_CAPACITY;

    friend bool operator==(const TerrainRequest&, const TerrainRequest&) = default;
};

[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_random_terrain(
    const TerrainRequest& request, const DirArchive& level);

// A drawn map: its 1920 x 696 picture (ltri::decode) takes the outline's
// place (the generator's style 1); the rest is the random terrain's. WA.exe
// passes a seed of -1, whose complexity nothing then reads, and the map's
// cavern flag only as the border.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_custom_bitmap(
    const TerrainRequest& request, const DirArchive& level, const ltri::Picture& picture);

// A seeded map's request: six rolls of the rolling seed (srand, then
// rand() << 16 plus rand()). The seed is the rolling seed itself, the object
// seed the first roll, the variant the second's low two bits, the objects
// and bridges percents the third and fourth modulo 101; the fifth picks the
// theme, modulo 29 from logic 43 (and at -4), else modulo 28 skipping
// "Tools". No water, no cavern, an edge of -1, a spawn limit of 32 whatever
// the match's gates.
struct SeededTerrain {
    TerrainRequest request;
    std::uint32_t terrain = 0;       // the theme's index; its Level.dir is the archive the build needs
    std::uint32_t rolling_seed = 0;  // after the six rolls

    friend bool operator==(const SeededTerrain&, const SeededTerrain&) = default;
};

[[nodiscard]] SeededTerrain seeded_terrain(const SeededMap& map, std::string_view data_root = DEFAULT_DATA_ROOT);

}  // namespace wh::assets
