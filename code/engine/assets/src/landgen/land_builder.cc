// SPDX-License-Identifier: GPL-3.0-or-later
// The land build: the gates, the directories and the dispatch by map kind;
// and a replay's named map.
#include <wh/assets/landgen/land_builder.hh>

#include <wh/assets/landgen/island.hh>
#include <wh/assets/landgen/random_terrain.hh>

#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <utility>

namespace wh::assets {

namespace {

// The preview's new random map: the seed's high word gives its shape, the
// cavern by its low three bits and the variant by its low two.
constexpr std::uint32_t RANDOM_MAP_SHAPE_SHIFT = 16;
constexpr std::uint32_t RANDOM_MAP_CAVERN_BITS = 7;
constexpr std::uint32_t RANDOM_MAP_FIRST_CAVERN = 4;
constexpr std::uint32_t RANDOM_MAP_VARIANT_BITS = 3;
constexpr std::uint32_t RANDOM_MAP_LEAST_OBJECTS = 50;
constexpr std::uint32_t RANDOM_MAP_PERCENTS = 101;
constexpr std::uint32_t RANDOM_MAP_TERRAINS = 28;
constexpr std::uint32_t CHRISTMAS_TERRAIN = 21;
constexpr std::int32_t DECEMBER = 12;
constexpr std::int32_t CHRISTMAS = 25;

// The seed a drawn map gives the theme.
constexpr std::uint32_t CUSTOM_BITMAP_SEED = 0xFFFFFFFF;

// A named map's island: no water, a spawn limit of 32 and, for a named map,
// a quota of 18.
constexpr std::uint16_t NAMED_MAP_SPAWN_QUOTA = 18;

LandBuildFailure refused(LandBuildError error) {
    return LandBuildFailure{.error = error, .detail = {}, .write_error = std::nullopt};
}

// The water percent's cap.
std::int32_t capped_water(std::int32_t water_percent, std::optional<std::int32_t> cap) {
    if (!cap || static_cast<std::uint32_t>(water_percent) <= static_cast<std::uint32_t>(*cap)) {
        return water_percent;
    }

    return water_percent < 0 ? 0 : *cap;
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_png_map(const ThmFile& map, const LandLimits& limits,
                                                                         const LandArchives& archives) {
    if (!map.picture) {
        return std::unexpected(refused(LandBuildError::PICTURE_INVALID));
    }

    const MapHeader& header = map.header;
    auto theme = land_theme_directory(ThmType::PNG, header.terrain().index, archives.data_root);
    if (!theme) {
        return std::unexpected(refused(LandBuildError::UNKNOWN_TERRAIN));
    }

    const IslandRequest request{
        .theme_directory = std::move(*theme),
        .water_directory = land_water_directory(archives.data_root),
        .water_percent = capped_water(header.water_percent, limits.water_percent_cap),
        .object_seed = header.seed,
        .border = header.cavern,
        .spawn_limit = island_spawn_limit(limits, header.spawn_quota),
        .spawn_quota = header.spawn_quota,
    };
    return build_island(*map.picture, request, archives.level);
}

// oldest_map_version on a generated or drawn map with its water as the
// generator takes it: the random terrain's edge argument.
std::int32_t map_version_tag(const ThmFile& map, std::int32_t water_percent) {
    ThmFile taken{.type = map.type, .header = map.header, .picture = {}, .ltri_picture = {}};
    taken.header.water_percent = water_percent;
    return oldest_map_version(taken);
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_generated_map(const ThmFile& map,
                                                                               const LandLimits& limits,
                                                                               const LandArchives& archives) {
    const MapHeader& header = map.header;
    auto theme = land_theme_directory(ThmType::GENERATED, header.terrain().index, archives.data_root);
    if (!theme) {
        return std::unexpected(refused(LandBuildError::UNKNOWN_TERRAIN));
    }

    const std::int32_t water = capped_water(header.water_percent, limits.water_percent_cap);
    const TerrainRequest request{
        .theme_directory = std::move(*theme),
        .water_directory = land_water_directory(archives.data_root),
        .edge = map_version_tag(map, water),
        .water_percent = water,
        .seed = header.seed,
        .object_seed = header.object_seed,
        .cavern = header.cavern,
        .variant = header.variant,
        .objects_percent = header.objects_percent,
        .bridges_percent = header.bridges_percent,
        .spawn_limit = limits.spawn_limit,
    };
    return build_random_terrain(request, archives.level);
}

// A drawn map's picture, decoded, goes to mono.tmp and the drawn-map
// generator with the header's water, object seed, objects, bridges and
// cavern; its seed is -1.
std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_drawn_map(const ThmFile& map, const LandLimits& limits,
                                                                           const LandArchives& archives) {
    const auto picture = ltri::decode(map.ltri_picture);
    if (!picture) {
        return std::unexpected(refused(LandBuildError::DRAWN_MAP_UNDECODED));
    }

    const MapHeader& header = map.header;
    auto theme = land_theme_directory(ThmType::DRAWN, header.terrain().index, archives.data_root);
    if (!theme) {
        return std::unexpected(refused(LandBuildError::UNKNOWN_TERRAIN));
    }

    const std::int32_t water = capped_water(header.water_percent, limits.water_percent_cap);
    const TerrainRequest request{
        .theme_directory = std::move(*theme),
        .water_directory = land_water_directory(archives.data_root),
        .edge = map_version_tag(map, water),
        .water_percent = water,
        .seed = CUSTOM_BITMAP_SEED,
        .object_seed = header.object_seed,
        .cavern = header.cavern,
        .variant = 0,
        .objects_percent = header.objects_percent,
        .bridges_percent = header.bridges_percent,
        .spawn_limit = limits.spawn_limit,
    };
    return build_custom_bitmap(request, archives.level, *picture);
}

// A file whose first three bytes are not "IMG" in any case goes to WA.exe's
// imaging library; a short file's missing bytes read as 0.
bool img_file(std::span<const std::uint8_t> picture) {
    constexpr std::string_view MAGIC = "img";

    if (picture.size() < MAGIC.size()) {
        return false;
    }

    for (std::size_t at = 0; at < MAGIC.size(); ++at) {
        if ((picture[at] | 0x20) != MAGIC[at]) {
            return false;
        }
    }

    return true;
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_named_map(const NamedMap& map,
                                                                           const LandArchives& archives) {
    if (!img_file(map.picture)) {
        return std::unexpected(refused(LandBuildError::DRAWN_MAP_UNDECODED));
    }

    const IslandRequest request{
        .theme_directory = named_map_theme_directory(archives.data_root),
        .water_directory = land_water_directory(archives.data_root),
        .water_percent = 0,
        .object_seed = map.rolling_seed,
        .border = named_map_cavern(map.name) ? 1 : 0,
        .spawn_limit = BASE_SPAWN_LIMIT,
        .spawn_quota = NAMED_MAP_SPAWN_QUOTA,
    };
    return build_named_island(map.picture, request, archives.level);
}

}  // namespace

std::string named_map_path(std::string_view name, std::string_view data_root) {
    return std::format("{}\\Image\\{}.img", data_root, name);
}

std::string named_map_theme_directory(std::string_view data_root) { return std::format("{}\\custom\\snow", data_root); }

bool named_map_cavern(std::string_view name) {
    constexpr std::array<std::string_view, 3> CAVERNS{"Horny", "Tech", "Junk"};
    return std::ranges::contains(CAVERNS, name);
}

RandomMap random_map(std::uint32_t seed, bool christmas) {
    const std::uint32_t r1 = roll_seed(seed);
    const std::uint32_t r2 = roll_seed(r1);
    const std::uint32_t r3 = roll_seed(r2);
    const std::uint32_t r4 = roll_seed(r3);
    const std::uint32_t shape = seed >> RANDOM_MAP_SHAPE_SHIFT;
    const std::uint32_t terrain = christmas ? CHRISTMAS_TERRAIN : r4 % RANDOM_MAP_TERRAINS;
    const MapHeader header{
        .seed = seed,
        .object_seed = r1,
        .cavern = (shape & RANDOM_MAP_CAVERN_BITS) >= RANDOM_MAP_FIRST_CAVERN ? 1 : 0,
        .variant = static_cast<std::int32_t>(shape & RANDOM_MAP_VARIANT_BITS),
        .no_indestructible_border = 1,
        .objects_percent = static_cast<std::int32_t>(RANDOM_MAP_LEAST_OBJECTS + r2 % RANDOM_MAP_LEAST_OBJECTS),
        .bridges_percent = static_cast<std::int32_t>(r3 % RANDOM_MAP_PERCENTS),
        .water_percent = 0,
        .terrain_word = pack_terrain({.index = terrain, .version = 1}),
        .reserved = 0,
        .spawn_quota = DEFAULT_SPAWN_QUOTA,
    };
    return RandomMap{.header = header, .rolling_seed = roll_seed(r4)};
}

bool christmas_day(std::int32_t month, std::int32_t day) { return month == DECEMBER && day == CHRISTMAS; }

std::uint32_t roll_seed(std::uint32_t seed) {
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = (state * 214013U) + 2531011U;
        return (state >> 16) & 0x7FFFU;
    };
    const std::uint32_t high = next();
    return (high << 16) + next();
}

std::optional<std::string> land_theme_directory(ThmType type, std::uint32_t terrain_index, std::string_view data_root) {
    const auto name = terrain_name(terrain_index);
    if (!name) {
        return std::nullopt;
    }

    const std::string_view folder = type == ThmType::PNG ? "Custom" : "Level";
    return std::format("{}\\{}\\{}", data_root, folder, *name);
}

std::optional<std::string> land_level_archive_path(ThmType type, std::uint32_t terrain_index,
                                                   std::string_view data_root) {
    auto directory = land_theme_directory(type, terrain_index, data_root);
    if (directory) {
        *directory += "\\Level.dir";
    }

    return directory;
}

std::string land_water_directory(std::string_view data_root) { return std::format("{}\\water\\blue", data_root); }

std::int32_t island_spawn_limit(const LandLimits& limits, std::uint16_t spawn_quota) {
    if (limits.spawn_limit > BASE_SPAWN_LIMIT) {
        return limits.spawn_limit;
    }

    if (limits.quota_raises_spawn_limit && spawn_quota > BASE_SPAWN_LIMIT) {
        return spawn_quota;
    }

    return BASE_SPAWN_LIMIT;
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_land_file(const LandSource& source,
                                                                           const LandLimits& limits,
                                                                           const LandArchives& archives) {
    if (const auto* named = std::get_if<NamedMap>(&source)) {
        return build_named_map(*named, archives);
    }

    const ThmFile* map = std::get_if<ThmFile>(&source);
    if (map == nullptr) {
        return build_random_terrain(seeded_terrain(std::get<SeededMap>(source), archives.data_root).request,
                                    archives.level);
    }

    switch (map->type) {
    case ThmType::PNG:
        return build_png_map(*map, limits, archives);
    case ThmType::DRAWN:
        return build_drawn_map(*map, limits, archives);
    default:  // ThmType::GENERATED
        return build_generated_map(*map, limits, archives);
    }
}

}  // namespace wh::assets
