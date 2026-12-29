// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/light_words.hh>

#include <packing.hh>

#include <algorithm>
#include <utility>

namespace wh::gpu {

using renderer::gpu::Light;
using renderer::gpu::Lighting;

std::array<std::uint32_t, 4> lighting_rig(const Lighting& lighting) {
    return {std::clamp(lighting.ambient.at(0), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::clamp(lighting.ambient.at(1), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::clamp(lighting.ambient.at(2), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::min(lighting.back_share, WHOLE_COLOUR)};
}

std::uint32_t lighting_most(const Lighting& lighting) { return std::clamp(lighting.most, WHOLE_COLOUR, MOST_LIGHT); }

LightWords pack_lights(std::span<const Light> lights, std::int32_t width, std::int32_t height,
                       std::vector<std::uint32_t>& words) {
    LightWords result;
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 64;
    const std::span<const Light> drawn = lights.first(std::min(lights.size(), renderer::gpu::MOST_LIGHTS));
    words.clear();
    if (drawn.empty() || width <= 0 || height <= 0) {
        return {};
    }

    const std::size_t count = drawn.size();
    const std::int32_t tiles_x = (width + TILE - 1) / TILE;
    const std::int32_t tiles_y = (height + TILE - 1) / TILE;
    const auto tile_count = static_cast<std::size_t>(tiles_x) * static_cast<std::size_t>(tiles_y);
    std::vector<std::uint32_t> records(count * 4);

    struct TileSpan {
        std::int32_t first_x = 1;
        std::int32_t last_x = 0;
        std::int32_t first_y = 1;
        std::int32_t last_y = 0;
    };

    std::vector<TileSpan> spans(count);
    std::vector<std::uint32_t> tile_counts(tile_count, 0);

    const auto tile_range = [](std::int32_t centre, std::int32_t radius, std::int32_t side, std::int32_t tiles) {
        if (radius <= 0) {
            return std::pair{1, 0};
        }

        const std::int64_t low_pixel = static_cast<std::int64_t>(centre) - radius;
        const std::int64_t high_pixel = static_cast<std::int64_t>(centre) + radius;
        if (high_pixel < 0 || low_pixel >= side) {
            return std::pair{1, 0};
        }

        const auto clamp_tile = [tiles](std::int64_t pixel) {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(floor_div(pixel, TILE), 0, tiles - 1));
        };
        return std::pair{clamp_tile(low_pixel), clamp_tile(high_pixel)};
    };

    for (std::size_t index = 0; index < count; ++index) {
        const Light& light = drawn[index];
        const auto x = static_cast<std::int32_t>(
            std::clamp(light.x, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto y = static_cast<std::int32_t>(
            std::clamp(light.y, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto radius = static_cast<std::int32_t>(std::clamp(light.radius, 0, renderer::gpu::MOST_LIGHT_RADIUS));
        const std::uint32_t strength = std::min(light.strength, WHOLE);
        const bool emits = radius > 0 && strength > 0 &&
                           (light.colour.red != 0 || light.colour.green != 0 || light.colour.blue != 0) &&
                           x + radius > 0 && x - radius < width && y + radius > 0 && y - radius < height;
        if (emits) {
            if (!result.emits) {
                result.left = x - radius;
                result.top = y - radius;
                result.right = x + radius;
                result.bottom = y + radius;
            } else {
                result.left = std::min(result.left, x - radius);
                result.top = std::min(result.top, y - radius);
                result.right = std::max(result.right, x + radius);
                result.bottom = std::max(result.bottom, y + radius);
            }

            result.emits = true;
        }

        const std::size_t at = index * 4;
        records.at(at) = static_cast<std::uint32_t>(x);
        records.at(at + 1) = static_cast<std::uint32_t>(y);
        records.at(at + 2) = static_cast<std::uint32_t>(radius) | (strength << STRENGTH_SHIFT);
        records.at(at + 3) = packed_rgb(light.colour);

        const auto [first_x, last_x] = tile_range(x, radius, width, tiles_x);
        const auto [first_y, last_y] = tile_range(y, radius, height, tiles_y);
        spans.at(index) = {.first_x = first_x, .last_x = last_x, .first_y = first_y, .last_y = last_y};
        for (std::int32_t tile_y = first_y; tile_y <= last_y; ++tile_y) {
            for (std::int32_t tile_x = first_x; tile_x <= last_x; ++tile_x) {
                ++tile_counts.at(static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                 static_cast<std::size_t>(tile_x));
            }
        }
    }

    std::vector<std::uint32_t> starts(tile_count, 0);
    std::uint32_t total_entries = 0;
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        starts.at(tile) = total_entries;
        total_entries += tile_counts.at(tile);
    }

    std::vector<std::uint32_t> cursor = starts;
    std::vector<std::uint32_t> entries(total_entries);
    for (std::size_t index = 0; index < count; ++index) {
        const TileSpan& span = spans.at(index);
        for (std::int32_t tile_y = span.first_y; tile_y <= span.last_y; ++tile_y) {
            for (std::int32_t tile_x = span.first_x; tile_x <= span.last_x; ++tile_x) {
                const std::size_t tile = static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                         static_cast<std::size_t>(tile_x);
                entries.at(cursor.at(tile)++) = static_cast<std::uint32_t>(index);
            }
        }
    }

    const std::size_t header_words = tile_count * 4;
    const std::size_t records_word_offset = ((header_words + entries.size() + 3) / 4) * 4;
    words.assign(records_word_offset + records.size(), 0);
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        words.at(tile * 4) = starts.at(tile);
        words.at(tile * 4 + 1) = tile_counts.at(tile);
    }

    std::copy(entries.begin(), entries.end(), words.begin() + static_cast<std::ptrdiff_t>(header_words));
    std::copy(records.begin(), records.end(), words.begin() + static_cast<std::ptrdiff_t>(records_word_offset));
    result.count = count;
    result.records_offset = static_cast<std::uint32_t>(records_word_offset * 4);
    return result;
}

}  // namespace wh::gpu
