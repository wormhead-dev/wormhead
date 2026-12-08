// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/match_land.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/random_terrain.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/match_setup/game_data_loader.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace wh::match_setup {

std::optional<assets::NamedMap> read_named_map(const filesystem::GameFolder& folder, std::string_view name,
                                               std::uint32_t rolling_seed) {
    auto picture = folder.read(assets::named_map_path(name));
    if (!picture) {
        return std::nullopt;
    }

    return assets::NamedMap{.name = std::string(name), .picture = std::move(*picture), .rolling_seed = rolling_seed};
}

namespace {

namespace setup = sim::setup;

// The most colours land.dat's art may leave in the landscape's palette bank
// for the match to take the theme's art all the same.
constexpr std::size_t LEVEL_ART_COLOURS = 0x40;

constexpr setup::SetupStop UNREADABLE{.blocker = setup::SetupBlocker::UNPORTED, .detail = "land.dat does not read"};

sim::CollisionMask mask_of(const assets::Image& image) {
    const std::size_t size = std::min(image.stride * image.height, image.pixels.size());
    return {.width = image.width,
            .height = image.height,
            .stride = image.stride,
            .rows = {image.pixels.begin(), image.pixels.begin() + static_cast<std::ptrdiff_t>(size)}};
}

setup::SetupStop builder_stop(assets::LandBuildError error) {
    if (error == assets::LandBuildError::DRAWN_MAP_UNDECODED) {
        return {.blocker = setup::SetupBlocker::DRAWN_MAP, .detail = "a drawn map's 1-bit picture"};
    }

    return {.blocker = setup::SetupBlocker::UNPORTED, .detail = "WA.exe refuses the map's landscape"};
}

assets::LandLimits builder_limits(const sim::setup::LandLimits& limits) {
    return {.water_percent_cap = limits.water_percent_cap,
            .spawn_limit = limits.spawn_limit,
            .quota_raises_spawn_limit = limits.quota_raises_spawn_limit};
}

}  // namespace

std::expected<LandRead, sim::setup::SetupStop> read_land_facts(std::span<const std::uint8_t> land_dat) {
    assets::PaletteRegistry registry(1, 255);
    const auto land = assets::read_land(land_dat, registry);
    if (!land) {
        return std::unexpected(UNREADABLE);
    }

    LandRead read;
    sim::setup::LandFacts& facts = read.facts;
    facts.width = land->art.width;
    facts.height = land->art.height;
    facts.border = land->border;
    facts.water_bottom_percent = land->water_bottom_percent;

    for (const assets::LandPoint& point : land->spawn_points) {
        facts.spawn_points.push_back({.x = point.x, .y = point.y});
    }

    if (land->collision) {
        facts.collision = mask_of(*land->collision);
    }

    // The landscape takes the theme's art too when the art's own colours leave
    // the landscape's palette bank at 0x40 or fewer.
    if (land->theme_art_flag != 0 || registry.added().size() <= LEVEL_ART_COLOURS) {
        read.level_directory = land->theme_directory;
    }

    return read;
}

std::expected<BuiltLand, sim::setup::SetupStop> build_land(const assets::LandSource& source,
                                                           const sim::setup::LandLimits& limits,
                                                           const filesystem::GameFolder& folder) {
    const auto* thm = std::get_if<assets::ThmFile>(&source);
    std::optional<std::string> path;
    if (thm != nullptr) {
        path = assets::land_level_archive_path(thm->type, thm->header.terrain().index);
    } else if (std::holds_alternative<assets::NamedMap>(source)) {
        path = assets::named_map_theme_directory() + "\\Level.dir";
    } else {
        path = assets::land_level_archive_path(assets::ThmType::GENERATED,
                                               assets::seeded_terrain(std::get<assets::SeededMap>(source)).terrain);
    }

    if (!path) {
        return std::unexpected(
            setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED, .detail = "a terrain past the 29"});
    }

    const std::optional<assets::DirArchive> archive = open_archive(folder, *path);
    if (!archive) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED,
                                                .detail = "the theme's Level.dir does not open"});
    }

    auto land_dat = assets::build_land_file(source, builder_limits(limits), {.level = *archive});
    if (!land_dat) {
        return std::unexpected(builder_stop(land_dat.error().error));
    }

    std::optional<sim::setup::MapChoice> map;

    if (thm != nullptr) {
        map = sim::setup::MapChoice{.indestructible_border = thm->header.no_indestructible_border == 0};
    }

    // The builder's land.dat reads back.
    return read_land_facts(*land_dat).transform([&](LandRead read) {
        return BuiltLand{.land_dat = std::move(*land_dat), .read = std::move(read), .map = map};
    });
}

}  // namespace wh::match_setup
