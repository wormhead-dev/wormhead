// SPDX-License-Identifier: GPL-3.0-or-later
// The girder's cursor kept in view.
#include <wh/sim/teams/cursor_view.hh>

#include <match/registry.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/weapon_def.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t PIXEL = math::Fixed::ONE_RAW;
// By the rules a map without a border keeps the picture 16 below its top; with
// SettingsBlock::girder_cursor_kept_close a bordered map keeps it 8 inside.
constexpr std::int32_t UNBORDERED_TOP = 16;
constexpr std::int32_t BORDER_MARGIN = 8;

// By the rules the picture stays above the water, and the reach is from
// the picture's corner.

std::int32_t shifted(std::int32_t pixels) { return math::Fixed::from_int(pixels).raw(); }

std::int32_t whole(std::int32_t raw) { return raw >> math::Fixed::WHOLE_SHIFT; }

// The picture is wider or taller than the map: the cursor only stays on
// it.
CursorPoint on_the_map(const CursorKeptInView& limits, CursorPoint cursor) {
    cursor.x = cursor.x < 0 ? 0 : std::min(cursor.x, shifted(limits.map_width));
    cursor.y = cursor.y < 0 ? 0 : std::min(cursor.y, shifted(limits.map_height));
    return cursor;
}

// A pixel at a time toward the worm, across then down, until the cursor is
// within the reach.
CursorPoint pulled_into_reach(const CursorKeptInView& limits, CursorPoint cursor) {
    const std::int32_t corner_x = limits.reach_from_corner ? limits.width / -2 : 0;
    const std::int32_t corner_y = limits.reach_from_corner ? limits.height / -2 : 0;
    const std::int32_t worm_x = whole(limits.worm_x);
    const std::int32_t worm_y = whole(limits.worm_y);
    std::int32_t down = wrapping_sub(wrapping_add(whole(cursor.y), corner_y), worm_y);
    std::int32_t across = wrapping_sub(wrapping_add(whole(cursor.x), corner_x), worm_x);
    std::int32_t down_size = wrapping_abs(down);
    if (wrapping_add(down_size, wrapping_abs(across)) <= limits.reach) {
        return cursor;
    }

    for (;;) {
        if (across < 0) {
            cursor.x = wrapping_add(cursor.x, PIXEL);
        } else if (across > 0) {
            cursor.x = wrapping_sub(cursor.x, PIXEL);
        }

        across = wrapping_sub(wrapping_add(whole(cursor.x), corner_x), worm_x);
        const std::int32_t across_size = wrapping_abs(across);
        if (wrapping_add(across_size, down_size) <= limits.reach) {
            return cursor;
        }

        if (down < 0) {
            cursor.y = wrapping_add(cursor.y, PIXEL);
        } else if (down > 0) {
            cursor.y = wrapping_sub(cursor.y, PIXEL);
        }

        down = wrapping_sub(wrapping_add(whole(cursor.y), corner_y), worm_y);
        down_size = wrapping_abs(down);

        if (wrapping_add(down_size, across_size) <= limits.reach) {
            return cursor;
        }
    }
}

// How far `at` moves to lie within `low` and `high` (16.16): up to `low`
// from below, down to `high` from above, 0 inside.
std::int32_t push_inside(std::int32_t at, std::int32_t low, std::int32_t high) {
    if (const std::int32_t up = wrapping_sub(low, at); up > 0) {
        return up;
    }

    const std::int32_t down = wrapping_sub(high, at);
    return down < 0 ? down : 0;
}

}  // namespace

std::optional<CursorKeptInView> girder_cursor_limits(const MatchState& match, const Team& team) {
    const Weapon weapon = team.block.weapon;
    if (weapon != Weapon::GIRDER && weapon != Weapon::BRIDGEKIT) {
        return std::nullopt;
    }

    const auto handle = static_cast<std::size_t>(static_cast<std::uint32_t>(team.unhashed.target_handle));
    if (handle >= match.setup.target_images.size()) {
        return std::nullopt;
    }

    const auto& image = match.setup.target_images[handle];
    if (!image) {
        return std::nullopt;
    }

    const CollisionMask& picture = image.value();
    const Settings& settings = match.settings;
    const MatchSetup& setup = match.setup;
    const Rules rules = settings.rules();
    CursorKeptInView limits{.team = team.block.team,
                            .width = picture.width,
                            .height = picture.height,
                            .map_width = setup.map_width,
                            .map_height = setup.map_height,
                            .right = setup.map_width,
                            .bottom = setup.map_height};
    if (!rules.unbordered_cursor_to_top() && !setup.has_border) {
        limits.top = UNBORDERED_TOP;
    }

    if (settings.girder_cursor_kept_close && setup.has_border) {
        limits.top = BORDER_MARGIN;

        if (settings.roof_without_border) {
            limits.right = wrapping_sub(limits.right, BORDER_MARGIN);
            limits.bottom = wrapping_sub(limits.bottom, BORDER_MARGIN);
            limits.left = BORDER_MARGIN;
        }
    }

    if (rules.girder_above_water()) {
        limits.bottom = std::min(limits.bottom, match.data.frame.water_level);
    }

    if (!settings.girder_cursor_kept_close || settings.girder_reach == 0) {
        return limits;
    }

    // The worm's position query.
    const ObjectId worm = find_registered(match.objects, team.block.worm + 16 * team.block.team, RegistryKind::WORM);
    if (worm == NO_OBJECT) {
        return limits;
    }

    const EntityBlock& entity = match.objects.get<Worm>(worm).entity.block;
    limits.reach = settings.girder_reach;
    limits.worm_x = entity.x.raw();
    limits.worm_y = entity.y.raw();
    limits.reach_from_corner = !rules.girder_reach_from_middle();
    return limits;
}

CursorPoint kept_in_view(const CursorKeptInView& limits, CursorPoint cursor) {
    if (limits.map_width <= limits.width || limits.map_height <= limits.height) {
        return on_the_map(limits, cursor);
    }

    const std::int32_t half_width = limits.width / 2;
    const std::int32_t half_height = limits.height / 2;
    // Each side from where the picture started.
    const std::int32_t picture_left = wrapping_sub(whole(cursor.x), half_width);
    const std::int32_t picture_top = wrapping_sub(whole(cursor.y), half_height);
    if (picture_left < limits.left) {
        cursor.x = wrapping_add(cursor.x, shifted(wrapping_sub(limits.left, picture_left)));
    }

    if (picture_top < limits.top) {
        cursor.y = wrapping_add(cursor.y, shifted(wrapping_sub(limits.top, picture_top)));
    }

    if (wrapping_add(picture_left, limits.width) > limits.right) {
        cursor.x =
            wrapping_add(cursor.x, shifted(wrapping_sub(wrapping_sub(limits.right, picture_left), limits.width)));
    }

    if (wrapping_add(picture_top, limits.height) > limits.bottom) {
        cursor.y =
            wrapping_add(cursor.y, shifted(wrapping_sub(wrapping_sub(limits.bottom, picture_top), limits.height)));
    }

    if (limits.reach == 0) {
        return cursor;
    }

    cursor = pulled_into_reach(limits, cursor);

    // Back inside across, the push moving the cursor as far toward
    // the worm's height; then down, toward the worm's side.
    if (const std::int32_t push = push_inside(cursor.x, shifted(wrapping_add(half_width, limits.left)),
                                              shifted(wrapping_sub(limits.right, half_width)));
        push != 0) {
        cursor.x = wrapping_add(cursor.x, push);
        const std::int32_t size = wrapping_abs(push);
        cursor.y = cursor.y >= limits.worm_y ? wrapping_sub(cursor.y, size) : wrapping_add(cursor.y, size);
    }

    if (const std::int32_t push = push_inside(cursor.y, shifted(wrapping_add(half_height, limits.top)),
                                              shifted(wrapping_sub(limits.bottom, half_height)));
        push != 0) {
        cursor.y = wrapping_add(cursor.y, push);
        const std::int32_t size = wrapping_abs(push);
        cursor.x = cursor.x >= limits.worm_x ? wrapping_sub(cursor.x, size) : wrapping_add(cursor.x, size);
    }

    return cursor;
}

}  // namespace wh::sim
