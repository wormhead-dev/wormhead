// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the sizes and places of a frame's gaps.
#include <drawing/openings.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

constexpr std::int32_t TRIES_PER_GAP = 12;

bool apart(const Stretch& a, const Stretch& b, std::int32_t margin) {
    return a.to + margin < b.from || a.from > b.to + margin;
}

}  // namespace

std::vector<Stretch> gaps_in(math::RandomSource& random, Stretch line, const GapSizes& sizes) {
    std::vector<Stretch> gaps;
    const std::int32_t first = line.from + sizes.margin;
    std::int32_t missing = sizes.count;

    for (std::int32_t attempt = 0; attempt < sizes.count * TRIES_PER_GAP && missing > 0; ++attempt) {
        const std::int32_t size = random.between(sizes.narrowest, sizes.widest);
        const std::int32_t at = random.between(first, line.to - sizes.margin - size);
        const Stretch gap{at, at + size};

        if (std::ranges::all_of(gaps, [&](const Stretch& other) { return apart(gap, other, sizes.margin); })) {
            gaps.push_back(gap);
            --missing;
        }
    }

    std::ranges::sort(gaps, {}, &Stretch::from);
    return gaps;
}

std::int32_t floor_hole_width(math::RandomSource& random) {
    // A crate is 24 pixels wide, a worm 9.
    return random.chance(65) ? random.between(16, 23) : random.between(26, 40);
}

}  // namespace wh::shopper_map_generator
