// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/bloom.hh>

#include <wh/renderer/gpu/effects.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "bloom_internal.hh"

namespace wh::renderer::gpu {

namespace {

constexpr std::size_t CHANNEL_COUNT = 3;
constexpr std::uint32_t WHOLE = 256;

std::size_t cell_of(std::int32_t column, std::int32_t row, std::int32_t columns) {
    return ((static_cast<std::size_t>(row) * static_cast<std::size_t>(columns)) + static_cast<std::size_t>(column)) *
           CHANNEL_COUNT;
}

// a / b rounded down, b above 0.
std::int64_t floor_divide(std::int64_t dividend, std::int64_t divisor) {
    return dividend >= 0 ? dividend / divisor : -((-dividend + divisor - 1) / divisor);
}

GlowGrid empty_like(const GlowGrid& grid) {
    return {.cell = grid.cell,
            .columns = grid.columns,
            .rows = grid.rows,
            .channels = std::vector<std::uint32_t>(grid.channels.size())};
}

// One pass of blurred(): along the rows (`across`) or down the columns.
GlowGrid blurred_along(const GlowGrid& grid, std::int32_t radius, bool across) {
    GlowGrid made = empty_like(grid);
    const auto peak_weight = static_cast<std::uint64_t>(radius) + 1;
    const std::uint64_t total = peak_weight * peak_weight;

    for (std::int32_t row = 0; row < grid.rows; ++row) {
        for (std::int32_t column = 0; column < grid.columns; ++column) {
            std::array<std::uint64_t, CHANNEL_COUNT> sum{};

            const std::int32_t position = across ? column : row;
            const std::int32_t extent = across ? grid.columns : grid.rows;
            const std::int32_t before = std::min(radius, position);
            const std::int32_t after = std::min(radius, (extent - 1) - position);
            for (std::int32_t step = -before; step <= after; ++step) {
                const std::int32_t from_column = across ? column + step : column;
                const std::int32_t from_row = across ? row : row + step;

                const std::uint64_t weight = peak_weight - static_cast<std::uint64_t>(std::abs(step));
                const std::size_t from = cell_of(from_column, from_row, grid.columns);

                for (std::size_t channel = 0; channel < CHANNEL_COUNT; ++channel) {
                    sum.at(channel) += static_cast<std::uint64_t>(grid.channels.at(from + channel)) * weight;
                }
            }

            const std::size_t at = cell_of(column, row, grid.columns);

            for (std::size_t channel = 0; channel < CHANNEL_COUNT; ++channel) {
                made.channels.at(at + channel) = static_cast<std::uint32_t>(sum.at(channel) / total);
            }
        }
    }

    return made;
}

}  // namespace

std::int32_t grid_cells(std::int32_t pixels, std::int32_t cell) {
    return pixels <= 0 || cell <= 0 ? 0 : ((pixels - 1) / cell) + 1;
}

Between between(std::int32_t pixel, std::int32_t origin, std::int32_t cell, std::int32_t count) {
    if (cell <= 0 || count <= 0) {
        return {};
    }

    constexpr std::int64_t WAVE = 256;
    constexpr std::int64_t HALF = 128;
    const std::int64_t place = floor_divide(((static_cast<std::int64_t>(pixel) - origin) * WAVE) + HALF, cell) - HALF;
    const std::int64_t first = floor_divide(place, WAVE);
    const std::int64_t last = count - 1;
    return {.first = static_cast<std::int32_t>(std::clamp(first, std::int64_t{0}, last)),
            .second = static_cast<std::int32_t>(std::clamp(first + 1, std::int64_t{0}, last)),
            .on = static_cast<std::uint32_t>(place - (first * WAVE))};
}

GlowGrid blurred(const GlowGrid& grid, std::int32_t radius) {
    const std::int32_t reach = std::clamp(radius, 0, MOST_GLOW_RADIUS);
    return blurred_along(blurred_along(grid, reach, true), reach, false);
}

std::array<std::uint32_t, 3> grid_at(const GlowGrid& grid, std::int32_t x, std::int32_t y) {
    if (grid.cell <= 0 || grid.columns <= 0 || grid.rows <= 0) {
        return {};
    }

    const Between across = between(x, 0, grid.cell, grid.columns);
    const Between down = between(y, 0, grid.cell, grid.rows);
    std::array<std::uint32_t, 3> made{};

    for (std::size_t channel = 0; channel < CHANNEL_COUNT; ++channel) {
        const auto value = [&](std::int32_t column, std::int32_t row) {
            return static_cast<std::uint64_t>(grid.channels.at(cell_of(column, row, grid.columns) + channel));
        };
        const std::uint64_t upper =
            (value(across.first, down.first) * (WHOLE - across.on)) + (value(across.second, down.first) * across.on);
        const std::uint64_t lower =
            (value(across.first, down.second) * (WHOLE - across.on)) + (value(across.second, down.second) * across.on);
        made.at(channel) = static_cast<std::uint32_t>(((upper * (WHOLE - down.on)) + (lower * down.on)) /
                                                      (static_cast<std::uint64_t>(WHOLE) * WHOLE));
    }

    return made;
}

namespace {

template <typename Channel>
GlowGrid bright_grid(const std::vector<Channel>& pixels, const LayerPlanes& planes, const Bloom& bloom) {
    constexpr std::size_t RGBA = 4;
    constexpr std::uint32_t BRIGHTEST = 255;
    constexpr std::uint32_t RED_WEIGHT = 77;
    constexpr std::uint32_t GREEN_WEIGHT = 150;
    constexpr std::uint32_t BLUE_WEIGHT = 29;
    const std::int32_t cell = std::clamp(bloom.cell, 1, MOST_BLOOM_CELL);
    const std::uint32_t threshold = std::min(bloom.threshold, MOST_BLOOM_THRESHOLD);

    GlowGrid grid{.cell = cell, .columns = grid_cells(planes.width, cell), .rows = grid_cells(planes.height, cell)};
    grid.channels.resize(static_cast<std::size_t>(grid.columns) * static_cast<std::size_t>(grid.rows) * CHANNEL_COUNT);
    std::vector<std::uint64_t> sums(grid.channels.size());

    for (std::int32_t y = 0; y < planes.height; ++y) {
        for (std::int32_t x = 0; x < planes.width; ++x) {
            const std::size_t pixel =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(planes.width)) + static_cast<std::size_t>(x);
            if (!in_world(static_cast<Layer>(planes.layer.at(pixel)))) {
                continue;
            }

            const std::size_t at = pixel * RGBA;
            const std::uint32_t luma = ((pixels.at(at) * RED_WEIGHT) + (pixels.at(at + 1) * GREEN_WEIGHT) +
                                        (pixels.at(at + 2) * BLUE_WEIGHT)) /
                                       WHOLE;
            if (luma <= threshold) {
                continue;
            }

            const std::size_t into = cell_of(x / cell, y / cell, grid.columns);

            for (std::size_t channel = 0; channel < CHANNEL_COUNT; ++channel) {
                sums.at(into + channel) += (static_cast<std::uint32_t>(pixels.at(at + channel)) * (luma - threshold)) /
                                           (BRIGHTEST - threshold);
            }
        }
    }

    const std::uint64_t area = static_cast<std::uint64_t>(cell) * static_cast<std::uint64_t>(cell);

    for (std::size_t index = 0; index < sums.size(); ++index) {
        grid.channels.at(index) = static_cast<std::uint32_t>(sums.at(index) / area);
    }

    return grid;
}

template <typename Channel>
void bloom_into(RgbaImage& image, const std::vector<Channel>& pixels, const LayerPlanes& planes, const Bloom& bloom) {
    constexpr std::size_t RGBA = 4;
    constexpr std::uint32_t BRIGHTEST = 255;
    const GlowGrid glow = blurred(bright_grid(pixels, planes, bloom), bloom.radius);
    const std::uint32_t strength = std::min(bloom.strength, MOST_BLOOM_STRENGTH);

    for (std::int32_t y = 0; y < planes.height; ++y) {
        for (std::int32_t x = 0; x < planes.width; ++x) {
            const std::size_t pixel =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(planes.width)) + static_cast<std::size_t>(x);
            if (!in_world(static_cast<Layer>(planes.layer.at(pixel)))) {
                continue;
            }

            const std::array<std::uint32_t, 3> added = grid_at(glow, x, y);

            for (std::size_t channel = 0; channel < CHANNEL_COUNT; ++channel) {
                const std::size_t at = (pixel * RGBA) + channel;
                const std::uint64_t bright = (static_cast<std::uint64_t>(added.at(channel)) * strength) / WHOLE;
                image.pixels.at(at) =
                    static_cast<std::uint8_t>(std::min<std::uint64_t>(pixels.at(at) + bright, BRIGHTEST));
            }
        }
    }
}

}  // namespace

GlowGrid bloom_source(const RgbaImage& image, const LayerPlanes& planes, const Bloom& bloom) {
    if (image.width != planes.width || image.height != planes.height) {
        return {.cell = std::clamp(bloom.cell, 1, MOST_BLOOM_CELL)};
    }

    return bright_grid(image.pixels, planes, bloom);
}

void bloom(RgbaImage& image, const LayerPlanes& planes, const Bloom& bloom) {
    if (image.width != planes.width || image.height != planes.height) {
        return;
    }

    bloom_into(image, image.pixels, planes, bloom);
}

void bloom_overbright(RgbaImage& image, const std::vector<std::uint16_t>& pixels, const LayerPlanes& planes,
                      const Bloom& bloom) {
    bloom_into(image, pixels, planes, bloom);
}

}  // namespace wh::renderer::gpu
