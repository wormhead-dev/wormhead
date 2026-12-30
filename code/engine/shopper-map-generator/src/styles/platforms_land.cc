// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a Platforms map's walls, roof and ground. The numbers are the spread
// of their sizes, in pixels.
#include <styles/platforms_land.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace wh::shopper_map_generator {

namespace {

enum class RoofKind : std::uint8_t {
    WHOLE,
    DASHED,
    STEPPED
};

}  // namespace

PlatformsLand::PlatformsLand(math::RandomSource& random) {
    draw_walls(random);
    draw_roof(random);
    draw_ground(random);
    keep_air_open(random);
}

void PlatformsLand::draw_walls(math::RandomSource& random) {
    side_ = random.pick({12, 16, 20});
    roof_ = random.pick({12, 16, 20});
    canvas_.rect(0, 0, side_, MAP_HEIGHT);
    canvas_.rect(MAP_WIDTH - side_, 0, MAP_WIDTH, MAP_HEIGHT);

    for (const std::int32_t x : {0, MAP_WIDTH - side_}) {
        const std::int32_t gaps = random.pick({0, 1, 1, 2, 2});

        for (const Stretch& gap : gaps_in(random, {120, MAP_HEIGHT - 90}, {gaps, 40, 72, 60})) {
            canvas_.rect(x, gap.from, x + side_, gap.to, Paint::AIR);
        }
    }
}

void PlatformsLand::draw_roof(math::RandomSource& random) {
    const RoofKind kind =
        pick_weighted<RoofKind>(random, {{RoofKind::WHOLE, 4}, {RoofKind::DASHED, 4}, {RoofKind::STEPPED, 3}});
    canvas_.rect(0, 0, MAP_WIDTH, roof_);

    if (kind == RoofKind::DASHED) {
        std::int32_t x = random.between(90, 180);

        while (x < MAP_WIDTH - 150) {
            const std::int32_t gap = random.between(28, 60);
            canvas_.rect(x, 0, x + gap, roof_, Paint::AIR);
            x += gap + on_tiles(random.between(60, 230));
        }
    } else {
        const std::int32_t gaps = random.pick({0, 1, 2, 3});

        for (const Stretch& gap : gaps_in(random, {0, MAP_WIDTH}, {gaps, 46, 90, 150})) {
            canvas_.rect(gap.from, 0, gap.to, roof_, Paint::AIR);
        }
    }

    if (kind == RoofKind::STEPPED) {  // lower in places
        std::int32_t x = random.between(0, 200);

        while (x < MAP_WIDTH - 120) {
            const std::int32_t wide = on_tiles(random.between(90, 230));
            const std::int32_t drop = on_tiles(random.between(16, 60));
            const std::int32_t right = std::min(MAP_WIDTH, x + wide);

            if (canvas_.is_filled(x, 1, right, roof_ - 1)) {
                canvas_.rect(x, 0, right, roof_ + drop);
                add_underside(roof_ + drop, x, right);
            }

            x += wide + random.between(130, 330);
        }
    }

    add_underside(roof_, side_, MAP_WIDTH - side_);
}

void PlatformsLand::draw_ground(math::RandomSource& random) {
    constexpr std::int32_t TRIES_PER_HOLE = 3;
    constexpr std::int32_t MOST_HOLES = 3;
    floor_ = MAP_HEIGHT - random.pick({16, 20, 24});
    canvas_.rect(0, floor_, MAP_WIDTH, MAP_HEIGHT);
    std::int32_t x = 0;

    while (x < MAP_WIDTH) {
        std::int32_t wide = on_tiles(random.between(110, 330));

        if (MAP_WIDTH - x - wide < 90) {
            wide = MAP_WIDTH - x;
        }

        const std::int32_t top = floor_ - TILE * random.pick({0, 0, 0, 1, 1, 2, 3, 4});
        canvas_.rect(x, top, x + wide, MAP_HEIGHT);
        ground_.push_back({top, x, x + wide});
        add_top(top, std::max(side_, x), std::min(MAP_WIDTH - side_, x + wide));
        x += wide;
    }

    const std::int32_t tries = random.pick({1, 2, 2, 3}) * TRIES_PER_HOLE;
    std::int32_t holes = 0;

    for (std::int32_t attempt = 0; attempt < tries && holes < MOST_HOLES; ++attempt) {
        const std::int32_t size = floor_hole_width(random);
        const std::int32_t left = random.between(140, MAP_WIDTH - 140 - size);

        // Only in the middle of one step, not where two of them meet.
        if (std::ranges::any_of(
                ground_, [&](const Surface& step) { return step.left < left - 30 && left + size + 30 < step.right; })) {
            canvas_.rect(left, floor_ - 5 * TILE, left + size, MAP_HEIGHT, Paint::AIR);
            ++holes;
        }
    }
}

void PlatformsLand::keep_air_open(math::RandomSource& random) {
    const std::int32_t wide = random.between(330, 500);
    const std::int32_t tall = random.between(170, 230);
    const std::int32_t x = random.between(side_ + 60, MAP_WIDTH - side_ - 60 - wide);
    const std::int32_t y = random.between(130, 340);
    canvas_.keep_open(Box{x, y, x + wide, y + tall});
}

std::optional<std::int32_t> PlatformsLand::ground_at(std::int32_t left, std::int32_t right) const {
    if (!canvas_.is_filled(left, MAP_HEIGHT - 6, right, MAP_HEIGHT - 1)) {
        return std::nullopt;
    }

    std::int32_t highest = floor_;

    for (const Surface& step : ground_) {
        if (step.left < right && left < step.right) {
            highest = std::min(highest, step.y);
        }
    }

    return highest;
}

}  // namespace wh::shopper_map_generator
