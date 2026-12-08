// SPDX-License-Identifier: GPL-3.0-or-later
#include <maps/map_picture.hh>

#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/game/replays/replay_map.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::game {

namespace {

// The land's colours take every index but 0, which is no land.
constexpr std::uint8_t FIRST_LAND_INDEX = 1;
constexpr std::uint8_t LAST_LAND_INDEX = 255;
constexpr std::int32_t FULL_PERCENT = 100;
constexpr std::uint8_t OPAQUE = 255;
constexpr std::size_t RGBA = 4;

struct Sum {
    std::uint32_t red = 0;
    std::uint32_t green = 0;
    std::uint32_t blue = 0;
    std::uint32_t land = 0;
    std::uint32_t all = 0;
};

// Whether the land covers (x, y): its collision mask where it has one, its
// art otherwise.
bool covered(const assets::Land& land, std::int32_t x, std::int32_t y) {
    return land.collision ? land.collision->pixel(x, y) != 0 : land.art.pixel(x, y) != 0;
}

std::size_t pixel_at(std::int32_t x, std::int32_t y) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(MAP_PICTURE_WIDTH) + static_cast<std::size_t>(x)) *
           RGBA;
}

void put(MapPicture& picture, std::int32_t x, std::int32_t y, assets::Rgb colour, std::uint8_t alpha) {
    const std::size_t at = pixel_at(x, y);
    picture.rgba[at] = colour.red;
    picture.rgba[at + 1] = colour.green;
    picture.rgba[at + 2] = colour.blue;
    picture.rgba[at + 3] = alpha;
}

// Each pixel of the land's part the average of the map's land pixels under
// it, with as much cover as they give. Only the map above its water line
// shows, the land under the water cut away: it is scaled down to fit, never
// up, and stands on the picture's foot, in the middle.
MapPicture picture_of(const assets::Land& land, const assets::PaletteRegistry& colours) {
    const std::int32_t map_width = std::max<std::int32_t>(1, land.art.width);
    const auto water_percent =
        static_cast<std::int32_t>(std::min(land.water_bottom_percent, static_cast<std::uint32_t>(FULL_PERCENT)));
    const std::int32_t map_height =
        std::max<std::int32_t>(1, land.art.height * (FULL_PERCENT - water_percent) / FULL_PERCENT);
    const std::int32_t width =
        std::max(1, std::min({MAP_PICTURE_WIDTH, map_width, map_width * MAP_PICTURE_HEIGHT / map_height}));
    const std::int32_t height = std::max(1, std::min({MAP_PICTURE_HEIGHT, map_height, map_height * width / map_width}));
    const std::int32_t left_edge = (MAP_PICTURE_WIDTH - width) / 2;
    const std::int32_t top_edge = MAP_PICTURE_HEIGHT - height;

    MapPicture picture{.width = MAP_PICTURE_WIDTH, .height = MAP_PICTURE_HEIGHT, .rgba = {}};
    picture.rgba.resize(static_cast<std::size_t>(MAP_PICTURE_WIDTH) * static_cast<std::size_t>(MAP_PICTURE_HEIGHT) *
                        RGBA);
    for (std::int32_t row = 0; row < height; ++row) {
        const std::int32_t top = row * map_height / height;
        const std::int32_t bottom = std::max(top + 1, (row + 1) * map_height / height);
        for (std::int32_t column = 0; column < width; ++column) {
            const std::int32_t left = column * map_width / width;
            const std::int32_t right = std::max(left + 1, (column + 1) * map_width / width);
            Sum sum;
            for (std::int32_t y = top; y < bottom; ++y) {
                for (std::int32_t x = left; x < right; ++x) {
                    ++sum.all;
                    if (covered(land, x, y)) {
                        const assets::Rgb colour = colours.colour(land.art.pixel(x, y));
                        sum.red += colour.red;
                        sum.green += colour.green;
                        sum.blue += colour.blue;
                        ++sum.land;
                    }
                }
            }

            if (sum.land == 0) {
                continue;
            }

            const auto mean = [&sum](std::uint32_t part) { return static_cast<std::uint8_t>(part / sum.land); };
            put(picture, left_edge + column, top_edge + row,
                assets::Rgb{.red = mean(sum.red), .green = mean(sum.green), .blue = mean(sum.blue)},
                static_cast<std::uint8_t>(sum.land * OPAQUE / sum.all));
        }
    }

    return picture;
}

}  // namespace

std::optional<MapPicture> map_picture(std::span<const std::uint8_t> land_dat) {
    assets::PaletteRegistry colours(FIRST_LAND_INDEX, LAST_LAND_INDEX);
    const auto land = assets::read_land(land_dat, colours);
    if (!land) {
        return std::nullopt;
    }

    return picture_of(*land, colours);
}

}  // namespace wh::game
