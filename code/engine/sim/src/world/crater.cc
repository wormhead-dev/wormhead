// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/crater.hh>

#include <world/line.hh>
#include <world/terrain_undo.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/land_edit.hh>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

constexpr std::int32_t LARGEST_STENCIL_RADIUS = 100;
constexpr std::int32_t LARGEST_RADIUS = 200;
constexpr std::int32_t STENCIL_CLASSES = 16;

// floor(sqrt(value)), as the game's square root, truncated, gives it for
// the integers it is fed.
std::int64_t whole_root(std::int64_t value) {
    if (value <= 0) {
        return 0;
    }

    auto root = static_cast<std::int64_t>(std::sqrt(static_cast<double>(value)));
    while (root * root > value) {
        --root;
    }

    // A double's root of a value below 2^62 is never a whole step short.
    assert((root + 1) * (root + 1) > value);
    return root;
}

// The radius of the disc the crater cuts.
std::int32_t disc_radius(std::int32_t radius, Rules rules) {
    radius = std::max(radius, 0);

    if (radius > LARGEST_STENCIL_RADIUS) {
        if (rules.crater_own_disc()) {
            return std::min(radius, LARGEST_RADIUS);
        }

        radius = LARGEST_STENCIL_RADIUS;
    }

    // Stencil class k is a disc of radius 94 * k / 15 + 6 in a buffer of
    // radius 94 * k / 15 + 11.
    const std::int32_t size_class = std::min(15 * radius / 100, STENCIL_CLASSES - 1);
    return 94 * size_class / 15 + 6;
}

void clear_pixel(CollisionMask& mask, std::int64_t x, std::int64_t y) {
    if (x < 0 || y < 0 || y >= mask.height || x >= static_cast<std::int64_t>(mask.stride) * 8) {
        return;
    }

    const std::size_t at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
    if (at < mask.rows.size()) {
        mask.rows[at] = static_cast<std::uint8_t>(mask.rows[at] & ~(1u << (x % 8)));
    }
}

}  // namespace

bool cut_landscape_mask(MatchState& match, std::size_t type, std::int32_t x, std::int32_t y) {
    Landscape& landscape = match.landscape;
    assert(type < LANDSCAPE_CUT_COUNT);
    const auto& cut = match.setup.landscape_cuts[type];
    if (!cut) {
        match.unported.note("a landscape cut shape the game data did not give, as the land is cut");
        return false;
    }

    const CollisionMask& shape = cut->mask;
    // The undo saves the shape's rectangle first, of an indestructible
    // landscape too.
    const std::int32_t cut_left = math::wrapping_sub(x, cut->hot_x);
    const std::int32_t cut_top = math::wrapping_sub(y, cut->hot_y);
    save_terrain_undo(match, cut_left, cut_top, math::wrapping_add(cut_left, shape.width),
                      math::wrapping_add(cut_top, shape.height));

    if (landscape.indestructible) {
        return false;
    }

    const std::int64_t left = static_cast<std::int64_t>(x) - cut->hot_x;
    const std::int64_t top = static_cast<std::int64_t>(y) - cut->hot_y;

    for (std::int32_t row = 0; row < shape.height; ++row) {
        const std::int64_t py = top + row;
        if (py < landscape.clip_top || py >= landscape.clip_bottom) {
            continue;
        }

        for (std::int32_t column = 0; column < shape.width; ++column) {
            const std::int64_t px = left + column;
            const bool set =
                ((shape.rows[(static_cast<std::size_t>(row) * shape.stride) + static_cast<std::size_t>(column / 8)] >>
                  (column % 8)) &
                 1U) != 0;
            if (set && px >= landscape.clip_left && px < landscape.clip_right) {
                clear_pixel(landscape.mask, px, py);
            }
        }
    }

    return true;
}

void cut_landscape(MatchDelivery& delivery, std::size_t type, std::int32_t x, std::int32_t y) {
    if (cut_landscape_mask(delivery.context(), type, x, y)) {
        delivery.emit(LandCut{.type = static_cast<std::int32_t>(type), .x = x, .y = y});
    }
}

bool cut_meets_landscape(MatchState& match, std::size_t type, std::int32_t x, std::int32_t y) {
    assert(type < LANDSCAPE_CUT_COUNT);
    const auto& cut = match.setup.landscape_cuts[type];
    if (!cut) {
        match.unported.note("a landscape cut shape the game data did not give, tested against the landscape");
        return false;
    }

    const CollisionMask& shape = cut->mask;
    const std::int32_t left = math::wrapping_sub(x, cut->hot_x);
    const std::int32_t top = math::wrapping_sub(y, cut->hot_y);
    for (std::int32_t row = 0; row < shape.height; ++row) {
        for (std::int32_t column = 0; column < shape.width; ++column) {
            const bool set =
                ((shape.rows[(static_cast<std::size_t>(row) * shape.stride) + static_cast<std::size_t>(column / 8)] >>
                  (column % 8)) &
                 1U) != 0;
            if (set && landscape_solid(match, math::wrapping_add(left, column), math::wrapping_add(top, row))) {
                return true;
            }
        }
    }

    return false;
}

std::int32_t half_width(std::int32_t radius, std::int32_t row) {
    const auto r = static_cast<std::int64_t>(radius);
    const auto k = static_cast<std::int64_t>(row);
    return static_cast<std::int32_t>(whole_root(r * r + r - k * (k + 1)));
}

void cut_crater(MatchState& match, std::int32_t radius, std::int32_t x, std::int32_t y) {
    Landscape& landscape = match.landscape;
    if (landscape.indestructible) {
        return;
    }

    const std::int32_t disc = disc_radius(radius, match.settings.rules());
    // The undo saves the disc's buffer first: 5 pixels wider than the disc
    // on each side, centred on (x, y), 2 * (disc + 5) + 1 pixels square.
    const std::int32_t reach = disc + 5;
    save_terrain_undo(match, math::wrapping_sub(x, reach), math::wrapping_sub(y, reach),
                      math::wrapping_add(x, reach + 1), math::wrapping_add(y, reach + 1));

    // The stencil lands with its centre on (x, y); the row operation clears
    // the collision bits under it inside the clip (the landscape's mask,
    // operation 0; operations 1 and 2 draw the rim and the background).
    if (landscape.clip_right > static_cast<std::int64_t>(landscape.mask.stride) * 8 ||
        landscape.clip_bottom > landscape.mask.height) {
        match.unported.note("a crater clip larger than the collision mask");
    }

    const auto left = static_cast<std::int64_t>(landscape.clip_left);
    const auto top = static_cast<std::int64_t>(landscape.clip_top);
    const auto right = static_cast<std::int64_t>(landscape.clip_right);
    const auto bottom = static_cast<std::int64_t>(landscape.clip_bottom);

    for (std::int32_t row = 0; row < disc; ++row) {
        // A disc's radius is at least 6, so every row of it is 3 wide or more.
        const std::int64_t half = half_width(disc, row);
        assert(half > 0);

        for (const std::int64_t py : {static_cast<std::int64_t>(y) - row, static_cast<std::int64_t>(y) + row}) {
            if (py < top || py >= bottom) {
                continue;
            }

            const std::int64_t from = std::max<std::int64_t>(static_cast<std::int64_t>(x) - half + 1, left);
            const std::int64_t to = std::min<std::int64_t>(static_cast<std::int64_t>(x) + half, right);
            for (std::int64_t px = from; px < to; ++px) {
                clear_pixel(landscape.mask, px, py);
            }
        }
    }
}

}  // namespace wh::sim
