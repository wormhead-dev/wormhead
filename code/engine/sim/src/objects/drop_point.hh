// SPDX-License-Identifier: GPL-3.0-or-later
// Where a crate falls from or a worm is put, through the sampler they call: a
// place a box fits, picked with the match's generator among all such places
// on the map.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// The box that must fit, and the point in it that is the place.
struct DropBox {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t point_x = 0;
    std::int32_t point_y = 0;

    friend bool operator==(const DropBox&, const DropBox&) = default;
};

// The landscape's spawn pick's box: 24 by 29, the point 12 in and 19 down.
inline constexpr DropBox CRATE_BOX{.width = 24, .height = 29, .point_x = 12, .point_y = 19};
// The worm's respawn pick's: 9 by 16, the point 4 in and 9 down.
inline constexpr DropBox WORM_BOX{.width = 9, .height = 16, .point_x = 4, .point_y = 9};

struct DropPoint {
    math::Fixed x;
    math::Fixed y;

    friend bool operator==(const DropPoint&, const DropPoint&) = default;
};

// The generator a place is drawn with: the match's random step, which mixes in
// the frame, or the placement generator a worm being built draws from.
enum class DropRandom : std::uint8_t {
    MATCH,
    PLACEMENT,
};

// The landscape and the worms, crates and other solid entities are drawn
// into a picture; every place where the box overlaps none of it, and from
// which a fall does not reach the map's bottom, is a candidate. With
// `clear_of_worms` the air above the ground within 64 pixels of each worm,
// crate and some other entities is ruled out. The pick is the box's top of
// its free column (`from_top`; there a free column reaching the top of a map
// without a border starts above the map) or its bottom. No candidate: no
// point, and nothing is drawn from the generator. Below logic version -1 a
// crate's box is placed by the landscape's spawn pick's own tries instead:
// random points, each fallen to rest or, `from_top`, raised to the top of
// its free column.
[[nodiscard]] std::optional<DropPoint> find_drop_point(MatchState& match, bool from_top, bool clear_of_worms,
                                                       const DropBox& box = CRATE_BOX,
                                                       DropRandom random = DropRandom::MATCH);

// Where a worm goes when no place fits it (the worm's respawn pick's last
// resort, and the timeout's own below logic version 2): on a map with a
// border the middle, 64 pixels below the lowest place a worm may be put;
// on one without, a random column above the map, a quarter of its height
// up (seven pixels up from logic version 42). No point where WA.exe
// divides by a map of no width.
[[nodiscard]] std::optional<DropPoint> fallback_drop_point(MatchState& match, DropRandom random);

// A worm's box clear of the worms, or anywhere;
// failing both, on a bordered map from logic version 43 the middle a
// pixel above the lowest place a worm may be put, and otherwise the
// fallback, a bordered map's with the match's error shown.
[[nodiscard]] std::optional<DropPoint> pick_worm_respawn_position(MatchState& match, DropRandom random);

}  // namespace wh::sim
