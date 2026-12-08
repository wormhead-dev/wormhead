// SPDX-License-Identifier: GPL-3.0-or-later
// The island: the picture's wrap, the style-4 and style-5 parts of the
// theme and the generator's run, and the writer.
#include <wh/assets/landgen/island.hh>

#include <landgen/generator.hh>
#include <landgen/picture_ops.hh>
#include <landgen/spawn_search.hh>
#include <landgen/theme_art.hh>

#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/image.hh>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace wh::assets {

namespace {

// The PNG map's size rules for a match.
constexpr std::uint32_t MIN_WIDTH = 0x280;
constexpr std::uint32_t MIN_HEIGHT = 0x20;
constexpr std::uint32_t WIDTH_LIMIT = 0x7F00;
constexpr std::uint32_t HEIGHT_LIMIT = 0x7F60;
constexpr std::uint32_t SIZE_MULTIPLE = 8;

bool valid_size(const MapPicture& picture) {
    return picture.width >= MIN_WIDTH && picture.height >= MIN_HEIGHT && picture.width < WIDTH_LIMIT &&
           picture.height < HEIGHT_LIMIT && picture.width % SIZE_MULTIPLE == 0 && picture.height % SIZE_MULTIPLE == 0 &&
           picture.pixels.size() == static_cast<std::size_t>(picture.width) * picture.height;
}

LandBuildFailure failure(LandBuildError error, std::string detail = {}) {
    return landgen::build_failure(error, std::move(detail));
}

bool spawn_limits_fit(const IslandRequest& request) {
    return std::cmp_less_equal(request.spawn_limit, MAX_LAND_SPAWN_POINTS) &&
           std::cmp_less_equal(request.spawn_quota, MAX_LAND_SPAWN_POINTS);
}

// A generator over a width x height art, its masks and cell grid clear.
landgen::Generator island_generator(std::uint16_t width, std::uint16_t height, std::int32_t water_percent) {
    landgen::Generator generator;
    generator.width = width;
    generator.height = height;
    generator.water_percent = water_percent;
    generator.art = landgen::blank_picture(8, width, height);
    generator.collision = landgen::blank_picture(1, width, height);
    generator.display = landgen::blank_picture(1, width, height);
    generator.cells =
        landgen::blank_picture(8, static_cast<std::uint16_t>(width / 8), static_cast<std::uint16_t>(height / 8));
    return generator;
}

// The island from its art on: the theme, the generator's style 4 (both
// masks from the art) or 5 (the collision mask alone), the spawn search and
// the writer.
std::expected<std::vector<std::uint8_t>, LandBuildFailure> generate_island(landgen::Generator& generator,
                                                                           PaletteRegistry& registry,
                                                                           const IslandRequest& request,
                                                                           const DirArchive& level, bool both_masks) {
    const auto theme = landgen::load_theme_art(level, request.spawn_quota, registry);
    if (!theme) {
        return std::unexpected(theme.error());
    }

    generator.grass = theme->grass ? &*theme->grass : nullptr;
    generator.bridge = theme->bridge ? &*theme->bridge : nullptr;

    // The generator's run: the masks, then the object seed. Its bridge and object
    // passes get 0 attempts, so they only classify the cells.
    if (both_masks) {
        landgen::build_mask_from_art(generator, generator.display);
    }

    landgen::build_mask_from_art(generator, generator.collision);
    generator.random = request.object_seed;
    landgen::classify_cells(generator, 0, 0, generator.width / 8, generator.height / 8);
    auto points = landgen::place_spawn_points(generator, request.spawn_quota, request.spawn_limit);
    if (!points) {
        return std::unexpected(landgen::spawn_failure(points.error()));
    }

    Land land;
    land.border = static_cast<std::uint32_t>(std::clamp(request.border, 0, 1));
    land.water_bottom_percent = static_cast<std::uint32_t>(request.water_percent);
    land.theme_art_flag = request.spawn_quota;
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

std::array<std::uint8_t, 256> register_map_palette(const MapPicture& picture, PaletteRegistry& registry) {
    registry.reset();
    std::array<std::uint8_t, 256> table{};

    for (std::size_t entry = 1; entry <= picture.palette_count; ++entry) {
        table[entry] = registry.index_byte(entry < picture.palette_count ? picture.palette[entry] : Rgb{});
    }

    return table;
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_island(const MapPicture& picture,
                                                                        const IslandRequest& request,
                                                                        const DirArchive& level) {
    if (!valid_size(picture)) {
        return std::unexpected(failure(LandBuildError::PICTURE_INVALID));
    }

    if (picture.palette_count >= picture.palette.size()) {
        return std::unexpected(failure(LandBuildError::PALETTE_TOO_LARGE));
    }

    if (!spawn_limits_fit(request)) {
        return std::unexpected(failure(LandBuildError::SPAWN_LIMIT_TOO_LARGE));
    }

    PaletteRegistry registry(ISLAND_REGISTRY_FIRST, ISLAND_REGISTRY_LAST);
    const auto table = register_map_palette(picture, registry);
    const auto width = static_cast<std::uint16_t>(picture.width);
    const auto height = static_cast<std::uint16_t>(picture.height);
    landgen::Generator generator = island_generator(width, height, request.water_percent);
    for (std::uint16_t y = 0; y < height; ++y) {
        for (std::uint16_t x = 0; x < width; ++x) {
            generator.art.pixels[y * generator.art.stride + x] = table[picture.pixels[std::size_t{y} * width + x]];
        }
    }

    return generate_island(generator, registry, request, level, true);
}

std::expected<std::vector<std::uint8_t>, LandBuildFailure> build_named_island(std::span<const std::uint8_t> picture,
                                                                              const IslandRequest& request,
                                                                              const DirArchive& level) {
    if (!spawn_limits_fit(request)) {
        return std::unexpected(failure(LandBuildError::SPAWN_LIMIT_TOO_LARGE));
    }

    // A named map's .img: the colours straight into the island's registry,
    // the pixels already its indices (the wrap skips the remap).
    PaletteRegistry registry(ISLAND_REGISTRY_FIRST, ISLAND_REGISTRY_LAST);
    const auto read = read_image(picture, registry, PixelAlignment::NONE);
    if (!read || read->image.bits_per_pixel != 8) {
        return std::unexpected(failure(LandBuildError::PICTURE_INVALID));
    }

    const Image& image = read->image;
    landgen::Generator generator = island_generator(image.width, image.height, request.water_percent);
    for (std::uint16_t y = 0; y < image.height; ++y) {
        std::ranges::copy(image.row(y).first(image.width),
                          generator.art.pixels.begin() + static_cast<std::ptrdiff_t>(y * generator.art.stride));
    }

    return generate_island(generator, registry, request, level, false);
}

}  // namespace wh::assets
