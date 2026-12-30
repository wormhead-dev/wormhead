// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace wh::game {

// A map of the game's map library (DATA\Image\<name>.img), by name, as WA's map
// list names it, and the seed the screen picked for it as it was chosen
// (match_setup::named_map_seed): the match's rolling seed, which the map's
// objects come from.
struct LibraryMap {
    std::string name;
    std::uint32_t seed = 0;

    friend bool operator==(const LibraryMap&, const LibraryMap&) = default;
};

// A map file as data\current.thm holds it: a saved map, or the one a host
// sent.
struct MapFile {
    std::vector<std::uint8_t> thm;
    // The style of the Shopper map the Map editor made it as, which the file
    // itself doesn't say; none for any other map.
    std::optional<shopper_map_generator::ShopperStyle> shopper{};

    friend bool operator==(const MapFile&, const MapFile&) = default;
};

// The map library's maps, as WA's map list shows them: sorted by name, ignoring
// case. (Its order puts a name in brackets after the others; none of the
// library's has them.)
[[nodiscard]] std::vector<std::string_view> library_maps();

// The match's map: a random map the game rolls from a seed, as it builds a
// recording's seeded map; a generated map the Map editor made, as the game
// builds a map file's; a map of the map library; or a map file.
using MatchMapSource = std::variant<assets::SeededMap, assets::MapHeader, LibraryMap, MapFile>;

// The random map `seed` rolls, for a match of this version of the game.
[[nodiscard]] MatchMapSource seeded_map(std::uint32_t seed);

// The map as a generated map's header, the one WA saves and builds it from: a
// seeded map's own seeds, shape, objects, bridges and theme, rolled as the
// game rolls them, with no border of its own; a generated map's own; a map
// file's header, when it reads. None for a map of the map library, and for a
// map file that doesn't read.
[[nodiscard]] std::optional<assets::MapHeader> map_header(const MatchMapSource& source);

struct MatchMap {
    MapPicture picture;
    // The theme's name, as the pages show it (theme_name); empty for a map
    // of the map library, whose theme is not one of the list's.
    std::string theme;
    // The places the game found for worms on it.
    std::size_t worm_places = 0;

    friend bool operator==(const MatchMap&, const MatchMap&) = default;
};

// The name of the game's theme `terrain` as the pages show it: the theme
// list's own, dash and all, as "-Forest" and "Forest" are two themes.
// Empty for no theme.
[[nodiscard]] std::string theme_name(std::uint32_t terrain);

// The map `source` names, built from the theme files in `game_folder` (and a
// map of the map library from its picture there), or why it can't be.
[[nodiscard]] std::expected<MatchMap, std::string> build_match_map(const MatchMapSource& source,
                                                                   const std::filesystem::path& game_folder);

}  // namespace wh::game
