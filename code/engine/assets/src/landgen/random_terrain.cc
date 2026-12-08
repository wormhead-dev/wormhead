// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain, with the style-0 parts of the theme and the
// generator's run.
#include <wh/assets/landgen/random_terrain.hh>

#include <landgen/fixed_math.hh>
#include <landgen/generator.hh>
#include <landgen/outline.hh>
#include <landgen/picture_ops.hh>
#include <landgen/placement.hh>
#include <landgen/spawn_search.hh>
#include <landgen/surface.hh>
#include <landgen/theme_art.hh>

#include <wh/assets/landgen/island.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/level_objects.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::assets {

namespace {

constexpr std::int32_t COMPLEXITY_BASE = 101;  // the seed's remainder and quotient by it
constexpr std::int32_t COMPLEXITY_SCALE = 50;
constexpr std::int32_t HALF = 0x8000;
constexpr std::int32_t TRIES_PER_HUNDRED = 32;  // 32 * percent / 100 bridges and objects
constexpr std::uint32_t PERCENT_ROLLS = 101;
constexpr std::uint32_t TERRAINS_FROM_43 = 29;
constexpr std::uint32_t TERRAINS_BEFORE_43 = 28;  // "Tools" (26) skipped
constexpr std::int32_t ALL_TERRAINS_LOGIC = 43;
constexpr std::int32_t OLD_ALL_TERRAINS_LOGIC = -4;

LandBuildFailure failure(LandBuildError error, std::string detail = {}) {
    return landgen::build_failure(error, std::move(detail));
}

// The subdivision's complexity and range from the seed.
void set_complexity(landgen::Generator& generator, std::uint32_t seed) {
    const auto signed_seed = static_cast<std::int32_t>(seed);
    const std::ldiv_t parts = std::ldiv(signed_seed, COMPLEXITY_BASE);
    const auto remainder = static_cast<std::int32_t>(parts.rem);
    const auto quotient = static_cast<std::int32_t>(parts.quot % COMPLEXITY_BASE);
    generator.complexity[0] = remainder * 0x10000 / COMPLEXITY_SCALE + HALF;
    generator.complexity[1] = quotient * 0x10000 / COMPLEXITY_SCALE + HALF;
    generator.random = seed;
    const std::uint32_t first = landgen::advance_random(generator);
    const std::uint32_t second = landgen::advance_random(generator);
    generator.complexity[2] = static_cast<std::int32_t>(first & 0xFFFF) + 0x10000;
    generator.complexity[3] = static_cast<std::int32_t>((second >> 1) & 0x7FFF) + 0x10000;
}

std::expected<Image, LandBuildFailure> required_picture(const DirArchive& level, std::string_view name,
                                                        PaletteRegistry& registry) {
    auto picture = landgen::load_picture(level, name, registry);
    if (!picture) {
        return std::unexpected(picture.error());
    }

    if (!*picture) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, std::string(name)));
    }

    return std::move(**picture);
}

}  // namespace

SeededTerrain seeded_terrain(const SeededMap& map, std::string_view data_root) {
    const std::uint32_t seed = map.rolling_seed;
    const std::uint32_t object_seed = roll_seed(seed);
    const std::uint32_t shape = roll_seed(object_seed);
    const std::uint32_t objects = roll_seed(shape);
    const std::uint32_t bridges = roll_seed(objects);
    const std::uint32_t theme = roll_seed(bridges);
    std::uint32_t terrain = 0;

    if (map.logic_version >= ALL_TERRAINS_LOGIC || map.logic_version == OLD_ALL_TERRAINS_LOGIC) {
        terrain = theme % TERRAINS_FROM_43;
    } else {
        terrain = theme % TERRAINS_BEFORE_43;

        if (terrain >= INSERTED_TERRAIN) {
            ++terrain;
        }
    }

    return SeededTerrain{
        .request =
            TerrainRequest{
                .theme_directory = land_theme_directory(ThmType::GENERATED, terrain, data_root).value_or(""),
                .water_directory = land_water_directory(data_root),
                .edge = -1,
                .water_percent = 0,
                .seed = seed,
                .object_seed = object_seed,
                .cavern = 0,
                .variant = static_cast<std::int32_t>(shape & 3),
                .objects_percent = static_cast<std::int32_t>(objects % PERCENT_ROLLS),
                .bridges_percent = static_cast<std::int32_t>(bridges % PERCENT_ROLLS),
                .spawn_limit = BASE_SPAWN_LIMIT,
                .outline_capacity = RANDOM_TERRAIN_OUTLINE_CAPACITY,
            },
        .terrain = terrain,
        .rolling_seed = roll_seed(theme),
    };
}

namespace {

// The generator's styles 0 and 1: a picture given (style 1, a drawn map)
// takes the outline's place.
std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_terrain(const TerrainRequest& request,
                                                                         const DirArchive& level,
                                                                         const ltri::Picture* picture) {
    if (std::cmp_greater(request.spawn_limit, MAX_LAND_SPAWN_POINTS)) {
        return std::unexpected(failure(LandBuildError::SPAWN_LIMIT_TOO_LARGE));
    }

    const std::int32_t cavern = std::clamp(request.cavern, 0, 1);
    const std::int32_t variant = std::clamp(request.variant, 0, 3);

    PaletteRegistry registry(ISLAND_REGISTRY_FIRST, ISLAND_REGISTRY_LAST);
    landgen::Generator generator;
    generator.width = RANDOM_TERRAIN_WIDTH;
    generator.height = RANDOM_TERRAIN_HEIGHT;
    generator.cavern = cavern;
    generator.water_percent = request.water_percent;
    generator.art = landgen::blank_picture(8, RANDOM_TERRAIN_WIDTH, RANDOM_TERRAIN_HEIGHT);

    if (picture != nullptr) {
        // mono.tmp's pixels, 1 for land.
        for (std::size_t y = 0; y < RANDOM_TERRAIN_HEIGHT; ++y) {
            std::copy_n(picture->pixels.begin() + static_cast<std::ptrdiff_t>(y * RANDOM_TERRAIN_WIDTH),
                        RANDOM_TERRAIN_WIDTH,
                        generator.art.pixels.begin() + static_cast<std::ptrdiff_t>(y * generator.art.stride));
        }
    }

    generator.collision = landgen::blank_picture(1, RANDOM_TERRAIN_WIDTH, RANDOM_TERRAIN_HEIGHT);
    generator.display = landgen::blank_picture(1, RANDOM_TERRAIN_WIDTH, RANDOM_TERRAIN_HEIGHT);
    generator.cells = landgen::blank_picture(8, RANDOM_TERRAIN_WIDTH / 8, RANDOM_TERRAIN_HEIGHT / 8);

    // The theme, style 0 or 1 alike.
    auto texture = required_picture(level, "text.img", registry);
    if (!texture) {
        return std::unexpected(texture.error());
    }

    if (!landgen::texture_readable(*texture)) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, "text.img"));
    }

    const auto theme = landgen::load_theme_art(level, RANDOM_TERRAIN_QUOTA, registry);
    if (!theme) {
        return std::unexpected(theme.error());
    }

    if (!theme->grass) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, "grass.img"));
    }

    const auto objects = read_level_objects(level, registry);
    if (!objects) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, objects.error().name));
    }

    generator.texture = &*texture;
    generator.grass = &*theme->grass;
    generator.bridge_left = theme->bridge_left ? &*theme->bridge_left : nullptr;
    generator.bridge = theme->bridge ? &*theme->bridge : nullptr;
    generator.bridge_right = theme->bridge_right ? &*theme->bridge_right : nullptr;
    generator.objects = *objects;

    const std::int32_t bridges = landgen::wrapping_mul(TRIES_PER_HUNDRED, request.bridges_percent) / 100;
    const std::int32_t placed = landgen::wrapping_mul(TRIES_PER_HUNDRED, request.objects_percent) / 100;
    if (bridges != 0 &&
        (generator.bridge_left == nullptr || generator.bridge == nullptr || generator.bridge_right == nullptr)) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, "bridge.img"));
    }

    if (placed != 0 && !check_object_placement(*objects)) {
        return std::unexpected(failure(LandBuildError::THEME_UNREADABLE, "index.txt"));
    }

    // The generator's run, style 0 or 1: only style 0 draws the outline.
    set_complexity(generator, request.seed);

    if (picture == nullptr && !landgen::build_outline(generator, landgen::preset_outline(cavern != 0, variant),
                                                      cavern != 0, request.outline_capacity)) {
        return std::unexpected(failure(LandBuildError::OUTLINE_OVERFLOW));
    }

    landgen::apply_texture(generator);
    landgen::apply_grass(generator, request.edge);
    landgen::build_mask_from_art(generator, generator.display);
    landgen::build_mask_from_art(generator, generator.collision);
    generator.random = request.object_seed;
    landgen::place_bridges(generator, bridges);
    generator.random = request.object_seed;
    landgen::place_objects(generator, placed);
    landgen::classify_cells(generator, 0, 0, generator.width / 8, generator.height / 8);
    auto points = landgen::place_spawn_points(generator, RANDOM_TERRAIN_QUOTA, request.spawn_limit);
    if (!points) {
        return std::unexpected(landgen::spawn_failure(points.error()));
    }

    Land land;
    land.border = static_cast<std::uint32_t>(cavern);
    land.water_bottom_percent = static_cast<std::uint32_t>(request.water_percent);
    land.theme_art_flag = RANDOM_TERRAIN_QUOTA;
    land.spawn_points = std::move(*points);
    land.art = std::move(generator.art);
    land.collision = std::move(generator.collision);
    land.mask = std::move(generator.display);
    land.theme_directory = request.theme_directory;
    land.water_directory = request.water_directory;
    auto file = write_land(land, registry);
    if (!file) {
        return std::unexpected(
            LandBuildFailure{.error = LandBuildError::UNWRITABLE, .detail = {}, .write_error = file.error()});
    }

    return std::move(*file);
}

}  // namespace

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_random_terrain(const TerrainRequest& request,
                                                                                const DirArchive& level) {
    return build_terrain(request, level, nullptr);
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_custom_bitmap(const TerrainRequest& request,
                                                                               const DirArchive& level,
                                                                               const ltri::Picture& picture) {
    if (picture.width != RANDOM_TERRAIN_WIDTH || picture.height != RANDOM_TERRAIN_HEIGHT ||
        picture.pixels.size() != std::size_t{RANDOM_TERRAIN_WIDTH} * RANDOM_TERRAIN_HEIGHT) {
        return std::unexpected(failure(LandBuildError::DRAWN_MAP_UNDECODED, "not 1920 x 696"));
    }

    return build_terrain(request, level, &picture);
}

}  // namespace wh::assets