// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::land_builder -- data\land.dat from a map, as WA.exe 3.8.1
// builds it before a match. The bytes equal the file WA.exe writes for the
// same map, limits and theme archive.
//
// The game picks the generator by the map's .thm type:
//   PNG (3)          the island: the picture as the art, no texture, no
//                    objects, no bridges; the masks from the art; the spawn
//                    search; in landgen/island.hh
//   DRAWN (1)  the drawn map: the 1-bit picture (ltri_picture.hh) in
//                    the outline's place, then as GENERATED; in
//                    build_custom_bitmap
//   GENERATED (2)    the random terrain: the preset outline subdivided and
//                    filled, the texture, the grass, the bridges and
//                    objects, the spawn search; in landgen/random_terrain.hh
// and a replay's seeded map (descriptor kind -1) as a random terrain with
// its parameters and theme rolled from the match's rolling seed
// (landgen/random_terrain.hh, seeded_terrain), and its named map
// (descriptor kind -2): the map library's picture as an island
// (landgen/island.hh, build_named_island).
//
// The match decides two gates (wh::sim::setup::land_limits computes them;
// this library takes the numbers), and the install decides the data folder
// ("Data", or "<drive>:\Data" when WA.exe runs from its CD), whose name
// land.dat records. Nothing here reads a file: the caller opens the theme's
// Level.dir, named by land_level_archive_path.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/map.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace wh::assets {

inline constexpr std::string_view DEFAULT_DATA_ROOT = "Data";
// The spawn limit with the gate closed, and the limit an island quota must
// pass to raise it.
inline constexpr std::uint16_t BASE_SPAWN_LIMIT = 32;

// The land build's gates, decided by the match.
struct LandLimits {
    // A water percent above the cap, compared unsigned, becomes the cap, or
    // 0 when it is negative. 50 for old peers below logic 72; none
    // otherwise.
    std::optional<std::int32_t> water_percent_cap;
    // The spawn gate: 32, or 300 at logic 59 and up with more than 18 worms
    // in the teams, or at logic 58 and up for scheme byte 0x11 of 8 and up
    // or the placed mines or oil drums setting neither 0 nor 8. An island
    // takes a limit above 32 as it is.
    std::uint16_t spawn_limit = BASE_SPAWN_LIMIT;
    // Logic 72 and up: with the gate closed, an island's spawn quota above
    // 32 is its limit.
    bool quota_raises_spawn_limit = false;

    friend bool operator==(const LandLimits&, const LandLimits&) = default;
};

// A replay's map descriptor of kind -1: a random map whose parameters the
// game rolls from the match's rolling seed, which it first sets to the
// descriptor's seed, the theme by the logic version.
struct SeededMap {
    std::uint32_t rolling_seed = 0;
    std::int32_t logic_version = 0;

    friend bool operator==(const SeededMap&, const SeededMap&) = default;
};

// A replay's map descriptor of kind -2: a map of the map library by name.
// The library names the file "<root>\Image\<name>.img" (named_map_path),
// which the caller reads; the game builds it as an island of style 5 under
// the snow theme of "custom" (named_map_theme_directory), no water, a spawn
// limit of 32 and a quota of 18, its object seed the match's rolling seed,
// which the game sets to the descriptor's seed first and rolls once
// (roll_seed). The maps named Horny, Tech and Junk are caverns
// (named_map_cavern).
struct NamedMap {
    std::string name;
    std::vector<std::uint8_t> picture;  // the file named_map_path names
    std::uint32_t rolling_seed = 0;     // the descriptor's seed

    friend bool operator==(const NamedMap&, const NamedMap&) = default;
};

using LandSource = std::variant<ThmFile, SeededMap, NamedMap>;

struct LandArchives {
    // <theme directory>\Level.dir (land_level_archive_path): soil.img,
    // grass.img and the bridge pictures. WA.exe throws "Land data read error"
    // when it does not open, so the caller reports that itself.
    const DirArchive& level;
    std::string_view data_root = DEFAULT_DATA_ROOT;
};

enum class LandBuildError : std::uint8_t {
    DRAWN_MAP_UNDECODED,      // .thm type 1: its LTRI picture does not decode (ltri::decode); a
                                // named map's picture that is not an .img, which WA.exe
                                // converts with its imaging library
    UNKNOWN_TERRAIN,            // a terrain index past the 29 (the game refuses such a map)
    PICTURE_INVALID,            // no picture, pixels other than width * height, or a size a PNG map may not have
                                // in a match (under 640 x 32, not multiples of 8, 32512 wide or 32608 high);
                                // a named map's .img that does not read (WA.exe reads through no picture)
                                // or is not 8-bit
    PALETTE_TOO_LARGE,          // 256 colours: the game may crash
    SPAWN_LIMIT_TOO_LARGE,      // a spawn limit or quota over 301, which the game never passes:
                                // the island's 301-point buffer would overflow
    THEME_UNREADABLE,           // a Level.dir picture the generator reads is unreadable, or missing where it
                                // is needed (the game crashes there); detail names it
    SPAWN_SEARCH_OUTSIDE_MASK,  // the spawn search reads past the collision mask (a map under about 120
                                // rows, or water outside 0..100): the game draws stray pixels there; or a
                                // named map 80 pixels wide, whose column wrap WA.exe divides by 0
    UNWRITABLE,                 // write_land refused the result; write_error says why
    OUTLINE_OVERFLOW,           // the random terrain's outline outgrows the game's 2048 points
};

struct LandBuildFailure {
    LandBuildError error = LandBuildError::THEME_UNREADABLE;
    std::string detail;                         // THEME_UNREADABLE: the record
    std::optional<LandWriteError> write_error;  // UNWRITABLE

    friend bool operator==(const LandBuildFailure&, const LandBuildFailure&) = default;
};

// The theme directory the generator opens and land.dat records: for a PNG
// map "<root>\Custom\<terrain>", for the others "<root>\Level\<terrain>".
// (Both put a terrain whose name starts with '+' under "data\"; none of the
// 29 does.) Nothing for a terrain index past the list.
[[nodiscard]] std::optional<std::string> land_theme_directory(ThmType type, std::uint32_t terrain_index,
                                                              std::string_view data_root = DEFAULT_DATA_ROOT);
// "<theme directory>\Level.dir".
[[nodiscard]] std::optional<std::string> land_level_archive_path(ThmType type, std::uint32_t terrain_index,
                                                                 std::string_view data_root = DEFAULT_DATA_ROOT);
// "<root>\water\blue", the water directory every generator records.
[[nodiscard]] std::string land_water_directory(std::string_view data_root = DEFAULT_DATA_ROOT);

// The spawn limit the game hands an island.
[[nodiscard]] std::int32_t island_spawn_limit(const LandLimits& limits, std::uint16_t spawn_quota);

// "<root>\Image\<name>.img": the picture of a named map.
[[nodiscard]] std::string named_map_path(std::string_view name, std::string_view data_root = DEFAULT_DATA_ROOT);

// "<root>\custom\snow", the theme of every named map; its Level.dir is the
// archive the build needs.
[[nodiscard]] std::string named_map_theme_directory(std::string_view data_root = DEFAULT_DATA_ROOT);

// Horny, Tech and Junk, compared case-sensitively, are caverns.
[[nodiscard]] bool named_map_cavern(std::string_view name);

// srand(seed), then (rand() << 16) + rand() with MSVC's rand: one roll of
// the rolling seed, as a named map and a seeded map's six make.
[[nodiscard]] std::uint32_t roll_seed(std::uint32_t seed);

// The map preview's new random map, from the map seed `seed` its 64-bit
// state gives, and the rolling seed it leaves. Five rolls of the seed
// (roll_seed) r1..r5 make it: the object seed r1, a cavern when bits 18..16
// of the seed are 4 or more, the variant bits 17..16, no indestructible
// border, objects 50 + r2 % 50, bridges r3 % 101, no water, and the terrain
// r4 % 28 (packed as the newest list's .thm header packs it), or 21 on
// Christmas Day; the rolling seed is r5.
struct RandomMap {
    MapHeader header;
    std::uint32_t rolling_seed = 0;

    friend bool operator==(const RandomMap&, const RandomMap&) = default;
};

[[nodiscard]] RandomMap random_map(std::uint32_t seed, bool christmas);

// Whether the day of the local calendar, `month` 1 to 12 and `day` 1 to 31,
// is 25 December, when WA.exe's new random map takes the snow theme.
[[nodiscard]] bool christmas_day(std::int32_t month, std::int32_t day);

// The bytes WA.exe writes to data\land.dat. `archives.level` must be the
// archive land_level_archive_path names for the map; the generator's
// palette registry starts fresh, as the island's does.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_land_file(const LandSource& source,
                                                                                         const LandLimits& limits,
                                                                                         const LandArchives& archives);

}  // namespace wh::assets
