// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/particle_words.hh>

#include <packing.hh>

#include <algorithm>
#include <utility>

namespace wh::gpu {

using renderer::gpu::Blend;
using renderer::gpu::Particle;

ParticleWords pack_particles(std::span<const Particle> particles, std::int32_t width, std::int32_t height,
                             std::vector<std::uint32_t>& words) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t BLEND_SHIFT = 8;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 16;
    const std::span<const Particle> drawn = particles.first(std::min(particles.size(), renderer::gpu::MOST_PARTICLES));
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
        const std::int64_t reach = static_cast<std::int64_t>(radius) * 16;
        const std::int64_t low_pixel = floor_div(static_cast<std::int64_t>(centre) - reach - 8, 16) - 1;
        const std::int64_t high_pixel = floor_div(static_cast<std::int64_t>(centre) + reach + 8, 16) + 1;
        if (high_pixel < 0 || low_pixel >= side) {
            return std::pair{1, 0};
        }

        const auto clamp_tile = [tiles](std::int64_t pixel) {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(floor_div(pixel, TILE), 0, tiles - 1));
        };
        return std::pair{clamp_tile(low_pixel), clamp_tile(high_pixel)};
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
        records.at(at + 2) = radius | (blend << BLEND_SHIFT) | (std::min(particle.strength, WHOLE) << STRENGTH_SHIFT);
        records.at(at + 3) = packed_rgb(particle.colour);

        const auto [first_x, last_x] = tile_range(centre_x, static_cast<std::int32_t>(radius), width, tiles_x);
        const auto [first_y, last_y] = tile_range(centre_y, static_cast<std::int32_t>(radius), height, tiles_y);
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
    return {.count = count, .records_offset = static_cast<std::uint32_t>(records_word_offset * 4)};
}

}  // namespace wh::gpu
