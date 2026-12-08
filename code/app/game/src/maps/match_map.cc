// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/maps/match_map.hh>

#include <maps/map_picture.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/map.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/ascii.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_land.hh>
#include <wh/sim/setup/land_limits.hh>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace wh::game {

namespace {

// A seeded map's border is the match's, not the map's: as a generated map
// it has none.
constexpr std::int32_t NO_BORDER = 1;

// What the game builds the map from, and its theme's name.
struct Land {
    assets::LandSource source;
    std::string theme;
};

std::expected<Land, std::string> land_of(const MatchMapSource& source) {
    if (const auto* seeded = std::get_if<assets::SeededMap>(&source)) {
        return Land{.source = *seeded, .theme = theme_name(assets::seeded_terrain(*seeded).terrain)};
    }

    if (const auto* header = std::get_if<assets::MapHeader>(&source)) {
        return Land{.source = assets::ThmFile{.type = assets::ThmType::GENERATED, .header = *header},
                    .theme = theme_name(header->terrain().index)};
    }

    if (const auto* library = std::get_if<LibraryMap>(&source)) {
        // The library's maps take a theme outside the list
        // (named_map_theme_directory): none to show.
        return Land{.source = assets::NamedMap{.name = library->name, .picture = {}, .rolling_seed = library->seed},
                    .theme = {}};
    }

    auto thm = assets::read_thm(std::get<MapFile>(source).thm);
    if (!thm) {
        return std::unexpected(std::string("the map file doesn't read"));
    }

    std::string theme = theme_name(thm->header.terrain().index);
    return Land{.source = std::move(*thm), .theme = std::move(theme)};
}

}  // namespace

std::vector<std::string_view> library_maps() {
    std::vector<std::string_view> names;
    for (const assets::ImageLandscape& landscape : assets::image_landscapes()) {
        names.push_back(landscape.name);
    }

    // WA's list sorts its names ignoring case. The game's table is in that
    // order already; the sort keeps the rule, whatever the table's order.
    std::ranges::sort(names, ids::less_ignoring_case);
    return names;
}

std::string theme_name(std::uint32_t terrain) { return std::string(assets::terrain_name(terrain).value_or("")); }

std::optional<assets::MapHeader> map_header(const MatchMapSource& source) {
    if (const auto* header = std::get_if<assets::MapHeader>(&source)) {
        return *header;
    }

    if (std::holds_alternative<LibraryMap>(source)) {
        return std::nullopt;
    }

    if (const auto* file = std::get_if<MapFile>(&source)) {
        const auto thm = assets::read_thm(file->thm);
        return thm ? std::optional(thm->header) : std::nullopt;
    }

    const assets::SeededTerrain rolled = assets::seeded_terrain(std::get<assets::SeededMap>(source));
    const assets::TerrainRequest& request = rolled.request;
    return assets::MapHeader{
        .seed = request.seed,
        .object_seed = request.object_seed,
        .cavern = request.cavern,
        .variant = request.variant,
        .no_indestructible_border = NO_BORDER,
        .objects_percent = request.objects_percent,
        .bridges_percent = request.bridges_percent,
        .water_percent = request.water_percent,
        .terrain_word = assets::pack_terrain({.index = rolled.terrain, .version = 0}),
        .reserved = 0,
        .spawn_quota = assets::DEFAULT_SPAWN_QUOTA,
    };
}

MatchMapSource seeded_map(std::uint32_t seed) {
    return assets::SeededMap{.rolling_seed = seed, .logic_version = match_setup::LIVE_LOGIC_VERSION};
}

std::expected<MatchMap, std::string> build_match_map(const MatchMapSource& source,
                                                     const std::filesystem::path& game_folder) {
    auto land = land_of(source);
    if (!land) {
        return std::unexpected(std::move(land.error()));
    }

    const filesystem::GameFolder folder(game_folder);
    if (auto* named = std::get_if<assets::NamedMap>(&land->source)) {
        // The library's picture, as the match reads it.
        auto read = match_setup::read_named_map(folder, named->name, named->rolling_seed);
        if (!read) {
            return std::unexpected(std::format("the map library has no {}", named->name));
        }

        *named = std::move(*read);
    }

    // Every kind takes the least limits here, the preview's. A seeded or
    // named map's spawn limit is its own, whatever the match; a match gives
    // a map file limits of its own.
    const auto built = match_setup::build_land(land->source, sim::setup::LandLimits{}, folder);
    if (!built) {
        return std::unexpected(std::format("the map can't be built: {}", built.error().detail));
    }

    auto picture = map_picture(built->land_dat);
    if (!picture) {
        return std::unexpected(std::string("the map built doesn't read"));
    }

    return MatchMap{.picture = std::move(*picture),
                    .theme = std::move(land->theme),
                    .worm_places = built->read.facts.spawn_points.size()};
}

}  // namespace wh::game
