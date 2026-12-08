// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/landscape_setup.hh>

#include <wh/sim/match/spawn_keys.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

// The first row under the water: (100 - percent) * height, both taken as
// 32-bit words and multiplied signed, then divided by 100 signed.
std::int32_t water_line(const LandFacts& land) {
    const std::uint32_t product = (100u - land.water_bottom_percent) * static_cast<std::uint32_t>(land.height);
    return static_cast<std::int32_t>(product) / 100;
}

// The clipped fill with colour 0 over the columns
// 0..right and the rows top..bottom, on a one-bit mask whose clip is the
// whole mask: every pixel bit inside is cleared (the 1-bit fill
// A byte memset when the columns are byte-aligned, otherwise pixel
// by pixel, LSB first), the row padding left alone.
void clear_rows(CollisionMask& mask, std::int32_t right, std::int32_t top, std::int32_t bottom) {
    const std::int32_t columns = std::min(right, mask.width);
    if (columns <= 0) {
        return;
    }

    const std::int32_t first_row = std::max(top, 0);
    const std::int32_t end_row = std::min(bottom, mask.height);
    const auto whole_bytes = static_cast<std::size_t>(columns) / 8;
    const auto last_bits = static_cast<std::uint32_t>(columns) % 8;
    for (std::int32_t row = first_row; row < end_row; ++row) {
        const std::size_t start = static_cast<std::size_t>(row) * mask.stride;
        std::fill_n(mask.rows.begin() + static_cast<std::ptrdiff_t>(start), whole_bytes, std::uint8_t{0});

        if (last_bits != 0) {
            std::uint8_t& last = mask.rows[start + whole_bytes];
            last = static_cast<std::uint8_t>(last & ~((1u << last_bits) - 1u));
        }
    }
}

}  // namespace

Landscape landscape_from_land(const LandFacts& land) {
    Landscape landscape;
    landscape.mask = land.collision;
    clear_rows(landscape.mask, land.width, water_line(land), land.height);
    landscape.clip_left = 0;
    landscape.clip_top = 0;
    landscape.clip_right = land.width;
    landscape.clip_bottom = land.height;
    landscape.indestructible = false;
    return landscape;
}

SpawnKeys spawn_keys_from_land(std::span<const LandFacts::SpawnPoint> points) {
    SpawnKeys keys;

    for (const LandFacts::SpawnPoint& point : points) {
        // x << 16 plus y, unsigned.
        const std::uint32_t key = (static_cast<std::uint32_t>(point.x) << 16) + static_cast<std::uint32_t>(point.y);
        add_spawn_key(keys, static_cast<std::int32_t>(key));
    }

    return keys;
}

}  // namespace wh::sim::setup
