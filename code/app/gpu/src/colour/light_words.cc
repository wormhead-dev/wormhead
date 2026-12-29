// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/light_words.hh>

#include <colour/tile_list.hh>
#include <packing.hh>

#include <algorithm>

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
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 64;
    const std::span<const Light> drawn = lights.first(std::min(lights.size(), renderer::gpu::MOST_LIGHTS));
    words.clear();
    if (drawn.empty() || width <= 0 || height <= 0) {
        return {};
    }

    const std::size_t count = drawn.size();
    std::vector<std::uint32_t> records(count * 4);
    TileList tiles(width, height, TILE);
    for (std::size_t index = 0; index < count; ++index) {
        const Light& light = drawn[index];
        const auto x = static_cast<std::int32_t>(
            std::clamp(light.x, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto y = static_cast<std::int32_t>(
            std::clamp(light.y, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto radius = static_cast<std::int32_t>(std::clamp(light.radius, 0, renderer::gpu::MOST_LIGHT_RADIUS));
        const std::uint32_t strength = std::min(light.strength, WHOLE_COLOUR);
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

        // A light without a radius is in no tile's list.
        if (radius > 0) {
            tiles.add({.left = std::int64_t{x} - radius,
                       .right = std::int64_t{x} + radius,
                       .top = std::int64_t{y} - radius,
                       .bottom = std::int64_t{y} + radius});
        } else {
            tiles.add_unlisted();
        }
    }

    const std::size_t records_word_offset = tiles.assemble(records, words);
    result.count = count;
    result.records_offset = static_cast<std::uint32_t>(records_word_offset * 4);
    return result;
}

}  // namespace wh::gpu
