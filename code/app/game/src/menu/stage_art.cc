// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/stage_art.hh>

#include <menu/gfx_sprite.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// A file's pixel 0 shows what is under it, and no bank hands index 0 out.
constexpr std::uint8_t CLEAR = 0;
constexpr std::int64_t PHASE_WHOLE = 0x10000;
constexpr std::int64_t PHASE_LAST = 0xFFFF;

// The island's shape, in its picture's pixels. Its ends round down over
// END columns by up to END_DROP rows, and its top rolls a row or two.
constexpr std::int32_t END = 14;
constexpr std::int32_t END_DROP = 10;
constexpr std::int32_t LONG_ROLL = 37;
constexpr std::int32_t LONG_ROLL_ROWS = 2;
constexpr std::int32_t SHORT_ROLL = 17;
constexpr std::int32_t SHORT_ROLL_ROWS = 1;
constexpr std::int32_t SHORT_ROLL_SHIFT = 11;
// Its underside hangs deepest in the middle and rolls more.
constexpr std::int32_t UNDER_ROLL = 43;
constexpr std::int32_t UNDER_ROLL_ROWS = 6;
constexpr std::int32_t UNDER_ROLL_SHIFT = 5;
constexpr std::int32_t LEAST_DEPTH = 4;
// Rows left clear under the island.
constexpr std::int32_t ROWS_BELOW = 2;
// A column thinner than this is no land.
constexpr std::int32_t LEAST_THICKNESS = 3;
// Where the texture starts on the island, so its plainest corner isn't
// what shows.
constexpr std::int32_t TEXTURE_SHIFT_X = 40;
constexpr std::int32_t TEXTURE_SHIFT_Y = 90;
// grass.img: the turf's tile, then the underside's, each this wide.
constexpr std::int32_t GRASS_TILE = 64;
// The turf stands this many rows over the ground, and the underside's
// strip is this many rows, on columns at least UNDERSIDE_THICKNESS thick.
constexpr std::int32_t TURF_RISE = 5;
constexpr std::int32_t UNDERSIDE_ROWS = 7;
constexpr std::int32_t UNDERSIDE_THICKNESS = 10;
// The land's edge, in the menu's ink.
constexpr assets::Rgb EDGE{.red = 0x1E, .green = 0x14, .blue = 0x20};

void put(renderer::IndexedImage& picture, std::int32_t x, std::int32_t y, std::uint8_t colour) {
    picture.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.stride)) +
                   static_cast<std::size_t>(x)] = colour;
}

bool solid(const renderer::IndexedImage& picture, std::int32_t x, std::int32_t y) {
    if (x < 0 || y < 0 || x >= picture.width || y >= picture.height) {
        return false;
    }

    return picture.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.stride)) +
                          static_cast<std::size_t>(x)] != CLEAR;
}

renderer::IndexedImage clear_picture(std::int32_t width, std::int32_t height) {
    return {.width = width,
            .height = height,
            .stride = width,
            .pixels = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))};
}

// A wave of straight lines, 0 to `rows` and back over `period` columns.
std::int32_t roll(std::int32_t x, std::int32_t period, std::int32_t rows) {
    return rows * std::abs((x % period) * 2 - period) / period;
}

// A picture of the theme's art, its pixels `bank`'s indices.
std::optional<assets::Image> art_picture(const assets::DirArchive& level, std::string_view name,
                                         assets::PaletteRegistry& bank) {
    const auto entry = level.find(name);
    if (!entry) {
        return std::nullopt;
    }

    const auto record = level.record(*entry);
    if (!record) {
        return std::nullopt;
    }

    auto read = assets::read_image(*record, bank, assets::PixelAlignment::DWORD);
    if (!read || read->image.width == 0 || read->image.height == 0) {
        return std::nullopt;
    }

    return std::move(read->image);
}

// For each column the rows the land fills, from `top` to before `bottom`.
struct Shape {
    std::vector<std::int32_t> top;
    std::vector<std::int32_t> bottom;
};

Shape island_shape(std::int32_t width, std::int32_t height, std::int32_t ground) {
    Shape shape;
    shape.top.reserve(static_cast<std::size_t>(width));
    shape.bottom.reserve(static_cast<std::size_t>(width));
    const std::int32_t depth = std::max(height - ROWS_BELOW - UNDER_ROLL_ROWS - LEAST_DEPTH - ground, 0);
    const std::int64_t last = std::max(width - 1, 1);
    for (std::int32_t x = 0; x < width; ++x) {
        const std::int32_t from_end = std::min(x, width - 1 - x);
        const std::int32_t short_of_end = std::max(END - from_end, 0);
        const std::int32_t top = ground + short_of_end * short_of_end * END_DROP / (END * END) +
                                 roll(x, LONG_ROLL, LONG_ROLL_ROWS) +
                                 roll(x + SHORT_ROLL_SHIFT, SHORT_ROLL, SHORT_ROLL_ROWS);
        // Deepest in the middle, and none at either end: 1 - u^4, with u
        // from -1 at the left end to 1 at the right.
        const std::int64_t off_middle = std::int64_t{2} * x - last;
        const std::int64_t fourth = off_middle * off_middle * off_middle * off_middle;
        const std::int64_t whole = last * last * last * last;
        const auto hang = static_cast<std::int32_t>(depth - depth * fourth / whole);
        shape.top.push_back(top);
        shape.bottom.push_back(ground + LEAST_DEPTH + hang + roll(x + UNDER_ROLL_SHIFT, UNDER_ROLL, UNDER_ROLL_ROWS));
    }

    return shape;
}

void fill_land(renderer::IndexedImage& picture, const Shape& shape, const assets::Image& texture) {
    for (std::int32_t x = 0; x < picture.width; ++x) {
        const auto column = static_cast<std::size_t>(x);
        const std::int32_t bottom = std::min(shape.bottom[column], picture.height);
        if (bottom - shape.top[column] < LEAST_THICKNESS) {
            continue;
        }

        for (std::int32_t y = std::max(shape.top[column], 0); y < bottom; ++y) {
            put(picture, x, y,
                texture.pixel((x + TEXTURE_SHIFT_X) % texture.width, (y + TEXTURE_SHIFT_Y) % texture.height));
        }
    }
}

// The land's pixels beside a clear one, or the picture's side, in `ink`.
void ink_edge(renderer::IndexedImage& picture, std::uint8_t ink) {
    const renderer::IndexedImage land = picture;
    constexpr std::array<std::array<std::int32_t, 2>, 4> BESIDE{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    for (std::int32_t y = 0; y < land.height; ++y) {
        for (std::int32_t x = 0; x < land.width; ++x) {
            const bool edge = solid(land, x, y) && std::ranges::any_of(BESIDE, [&](const auto& way) {
                                  return !solid(land, x + way[0], y + way[1]);
                              });
            if (edge) {
                put(picture, x, y, ink);
            }
        }
    }
}

// grass.img's underside tile along the land's bottom, over the ink.
void hang_underside(renderer::IndexedImage& picture, const Shape& shape, const assets::Image& grass) {
    if (grass.width < GRASS_TILE * 2) {
        return;
    }

    const std::int32_t rows = std::min<std::int32_t>(UNDERSIDE_ROWS, grass.height);
    for (std::int32_t x = 0; x < picture.width; ++x) {
        const auto column = static_cast<std::size_t>(x);
        const std::int32_t bottom = std::min(shape.bottom[column], picture.height);
        if (bottom - shape.top[column] < UNDERSIDE_THICKNESS) {
            continue;
        }

        for (std::int32_t row = 0; row < rows; ++row) {
            const std::uint8_t pixel = grass.pixel(GRASS_TILE + (x % GRASS_TILE), grass.height - 1 - row);
            if (pixel != CLEAR) {
                put(picture, x, bottom - 1 - row, pixel);
            }
        }
    }
}

// grass.img's turf tile along the land's top, standing over the ground.
void lay_turf(renderer::IndexedImage& picture, const Shape& shape, const assets::Image& grass) {
    if (grass.width < GRASS_TILE) {
        return;
    }

    for (std::int32_t x = 0; x < picture.width; ++x) {
        const auto column = static_cast<std::size_t>(x);
        const std::int32_t bottom = std::min(shape.bottom[column], picture.height);
        if (bottom - shape.top[column] < LEAST_THICKNESS) {
            continue;
        }

        for (std::int32_t row = 0; row < grass.height; ++row) {
            const std::int32_t y = shape.top[column] - TURF_RISE + row;
            const std::uint8_t pixel = grass.pixel(x % GRASS_TILE, row);
            if (pixel != CLEAR && y >= 0 && y < bottom - 1) {
                put(picture, x, y, pixel);
            }
        }
    }
}

}  // namespace

std::optional<StageSprite> stage_sprite(const assets::DirArchive& gfx, ids::Sprite sprite) {
    const auto read = gfx_sprite(gfx, sprite);
    if (!read) {
        return std::nullopt;
    }

    const std::uint16_t playback = read->sprite.playback();
    return StageSprite{
        .rate = read->sprite.animation_rate(),
        .loops = (playback & std::to_underlying(assets::SpritePlayback::LOOP)) != 0,
        .there_and_back = (playback & std::to_underlying(assets::SpritePlayback::PING_PONG)) != 0,
        .frames = read->sprite.frames().size(),
    };
}

std::int32_t stage_phase(const StageSprite& sprite, std::size_t frame) {
    const auto count = static_cast<std::int64_t>(std::max<std::size_t>(sprite.frames, 1));
    const std::int64_t shown = std::min(static_cast<std::int64_t>(frame), count - 1);
    // Rounded up: the frame's first phase.
    std::int64_t phase = ((shown * PHASE_WHOLE) + count - 1) / count;
    if (sprite.there_and_back) {
        phase = (phase + 1) / 2;
    }

    return static_cast<std::int32_t>(std::min(phase, PHASE_LAST));
}

std::optional<StageIsland> stage_island(const assets::DirArchive& level, assets::PaletteRegistry& bank,
                                        std::int32_t width, std::int32_t height, std::int32_t ground) {
    const auto texture = art_picture(level, "text.img", bank);
    if (!texture || width <= 0 || height <= 0) {
        return std::nullopt;
    }

    const Shape shape = island_shape(width, height, ground);
    StageIsland island{.picture = clear_picture(width, height), .ground = shape.top};
    fill_land(island.picture, shape, *texture);
    const auto grass = art_picture(level, "grass.img", bank);
    // The ink goes into the bank last, after the art a match would load: in
    // a full bank it is the art's nearest colour.
    std::uint8_t ink = bank.find_or_add(EDGE).value_or(CLEAR);
    if (ink == CLEAR) {
        ink = bank.find_nearest(EDGE).value_or(assets::NearestColour{.index = CLEAR}).index;
    }

    if (ink != CLEAR) {
        ink_edge(island.picture, ink);
    }

    if (grass) {
        hang_underside(island.picture, shape, *grass);
        lay_turf(island.picture, shape, *grass);
    }

    return island;
}

}  // namespace wh::game
