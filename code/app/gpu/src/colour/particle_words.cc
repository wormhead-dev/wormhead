// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/particle_words.hh>

#include <colour/tile_list.hh>
#include <packing.hh>

#include <algorithm>

namespace wh::gpu {

using renderer::gpu::Blend;
using renderer::gpu::Particle;

ParticleWords pack_particles(std::span<const Particle> particles, std::int32_t width, std::int32_t height,
                             std::vector<std::uint32_t>& words) {
    constexpr std::uint32_t BLEND_SHIFT = 8;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 16;
    // A particle's centre is in 16ths of a pixel, and its radius in pixels.
    constexpr std::int64_t SIXTEENTHS = 16;
    constexpr std::int64_t HALF_A_PIXEL = 8;
    const std::span<const Particle> drawn = particles.first(std::min(particles.size(), renderer::gpu::MOST_PARTICLES));
    words.clear();
    if (drawn.empty() || width <= 0 || height <= 0) {
        return {};
    }

    const std::size_t count = drawn.size();
    std::vector<std::uint32_t> records(count * 4);
    TileList tiles(width, height, TILE);
    // The first and the last pixel of a direction that a particle at `centre`
    // is listed for: the pixels its `reach`, its radius in 16ths, covers, with
    // a pixel to spare on each side.
    const auto low_pixel = [](std::int32_t centre, std::int64_t reach) {
        return floor_div(std::int64_t{centre} - reach - HALF_A_PIXEL, SIXTEENTHS) - 1;
    };
    const auto high_pixel = [](std::int32_t centre, std::int64_t reach) {
        return floor_div(std::int64_t{centre} + reach + HALF_A_PIXEL, SIXTEENTHS) + 1;
    };
    for (std::size_t index = 0; index < count; ++index) {
        const Particle& particle = drawn[index];
        const auto radius =
            static_cast<std::uint32_t>(std::clamp(particle.radius, 1, renderer::gpu::MOST_PARTICLE_RADIUS));
        const std::int32_t centre_x =
            std::clamp(particle.x, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND);
        const std::int32_t centre_y =
            std::clamp(particle.y, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND);
        const std::uint32_t blend = particle.blend == Blend::ADD ? 1U : 0U;
        const std::size_t at = index * 4;
        records.at(at) = static_cast<std::uint32_t>(centre_x);
        records.at(at + 1) = static_cast<std::uint32_t>(centre_y);
        records.at(at + 2) =
            radius | (blend << BLEND_SHIFT) | (std::min(particle.strength, WHOLE_COLOUR) << STRENGTH_SHIFT);
        records.at(at + 3) = packed_rgb(particle.colour);

        const std::int64_t reach = std::int64_t{radius} * SIXTEENTHS;
        tiles.add({.left = low_pixel(centre_x, reach),
                   .right = high_pixel(centre_x, reach),
                   .top = low_pixel(centre_y, reach),
                   .bottom = high_pixel(centre_y, reach)});
    }

    const std::size_t records_word_offset = tiles.assemble(records, words);
    return {.count = count, .records_offset = static_cast<std::uint32_t>(records_word_offset * 4)};
}

}  // namespace wh::gpu
