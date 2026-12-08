// SPDX-License-Identifier: GPL-3.0-or-later
// The texture and the grass.
#include <landgen/surface.hh>

#include <landgen/picture_ops.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::assets::landgen {

namespace {

constexpr std::int32_t RUN_COLUMNS = 256;
constexpr std::int32_t EDGE_COLUMNS = 64;

// A grass column's first and last set rows: the first is the height when it
// has none, the last -1.
struct Extent {
    std::int32_t top = 0;
    std::int32_t bottom = 0;
};

Extent extent_of(const Image& grass, std::int32_t column) {
    const std::int32_t height = grass.height;
    Extent extent{.top = 0, .bottom = height - 1};
    while (extent.top < height && grass.pixel(column, extent.top) == 0) {
        ++extent.top;
    }
    while (extent.bottom >= 0 && grass.pixel(column, extent.bottom) == 0) {
        --extent.bottom;
    }

    return extent;
}

}  // namespace

bool texture_readable(const Image& texture) {
    constexpr std::size_t PERIOD = TEXTURE_PERIOD;
    constexpr std::size_t TEXTURE_BYTES = PERIOD * PERIOD;
    return texture.pixels.size() >= TEXTURE_BYTES;
}

void apply_texture(Generator& generator) {
    const Image& texture = *generator.texture;
    Image& art = generator.art;

    for (std::int32_t y = 0; y < generator.height; ++y) {
        const std::size_t source_row = static_cast<std::size_t>(y & 0xFF) * TEXTURE_PERIOD;
        const std::size_t row = static_cast<std::size_t>(y) * art.stride;

        for (std::int32_t start = 0; start < generator.width; start += RUN_COLUMNS) {
            const std::int32_t end = std::min(start + RUN_COLUMNS, generator.width);
            const std::int32_t copied = (end - start) / 8 * 8;
            for (std::int32_t offset = 0; offset < copied; ++offset) {
                std::uint8_t& pixel = art.pixels[row + static_cast<std::size_t>(start + offset)];
                if (pixel != 0) {
                    pixel = texture.pixels[source_row + static_cast<std::size_t>(offset)];
                }
            }
        }
    }
}

void apply_grass(Generator& generator, std::int32_t edge) {
    const Image& grass = *generator.grass;
    const std::int32_t grass_height = grass.height;
    std::array<Extent, std::size_t{2} * EDGE_COLUMNS> extents{};
    std::int32_t highest_top = grass_height;  // var_418
    std::int32_t lowest_bottom = -1;          // var_414
    for (std::int32_t column = 0; column < 2 * EDGE_COLUMNS; ++column) {
        Extent& extent = extents[static_cast<std::size_t>(column)];
        extent = extent_of(grass, column);

        if (column < EDGE_COLUMNS) {
            highest_top = std::min(highest_top, extent.top);
        } else {
            lowest_bottom = std::max(lowest_bottom, extent.bottom);
        }
    }

    if (edge < -1) {
        highest_top = 0;
        lowest_bottom = grass_height - 1;

        for (std::size_t column = EDGE_COLUMNS; column < extents.size(); ++column) {
            --extents[column].top;
            --extents[column].bottom;
        }
    } else {
        const std::int32_t lowered = grass_height - lowest_bottom - 1;

        for (std::size_t column = 0; column < EDGE_COLUMNS; ++column) {
            extents[column].top -= highest_top;
            extents[column].bottom -= highest_top;
            extents[column + EDGE_COLUMNS].top += lowered;
            extents[column + EDGE_COLUMNS].bottom += lowered;
        }
    }

    Image& art = generator.art;
    const std::int32_t last_row = generator.height - 1;

    for (std::int32_t x = 0; x < generator.width; ++x) {
        const auto column = static_cast<std::size_t>(x & (EDGE_COLUMNS - 1));
        const Extent top_edge = extents[column];
        const Extent under_edge = extents[column + EDGE_COLUMNS];
        std::int32_t y = last_row;
        while (y > 0) {
            // Up to the next land, then up through it.
            while (art.pixel(x, y) == 0 && y > 0) {
                --y;
            }

            std::int32_t bottom = y;
            const std::int32_t run_bottom = y;
            bool open_above = false;

            if (art.pixel(x, y) != 0) {
                while (y > 0) {
                    --y;

                    if (art.pixel(x, y) == 0) {
                        open_above = true;
                        break;
                    }
                }
            }

            if (open_above && y > 0) {
                const std::int32_t half = (run_bottom - y + 1) / 2;
                for (std::int32_t depth = 0; depth < half && depth < grass_height; ++depth) {
                    if (depth < top_edge.top) {
                        set_pixel(art, x, depth + y + 1, 0);
                    } else if (depth < top_edge.bottom) {
                        set_pixel(art, x, depth + y + 1,
                                  grass.pixel(static_cast<std::int32_t>(column), highest_top + depth));
                    }
                }
            }

            if (bottom < last_row) {
                const std::int32_t half = (bottom - y) / 2;
                const std::int32_t offset = lowest_bottom - bottom;
                std::int32_t grass_row = grass_height - 1;
                for (std::int32_t step = 0; step < half && step < grass_height; ++step) {
                    if (grass_row > under_edge.bottom) {
                        set_pixel(art, x, bottom, 0);
                    } else if (grass_row > under_edge.top) {
                        set_pixel(art, x, bottom,
                                  grass.pixel(static_cast<std::int32_t>(column) + EDGE_COLUMNS, offset + bottom));
                    }

                    --grass_row;
                    --bottom;
                }
            }
        }
    }
}

}  // namespace wh::assets::landgen
