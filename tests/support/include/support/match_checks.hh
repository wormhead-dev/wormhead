// SPDX-License-Identifier: GPL-3.0-or-later
// Small helpers many of wh-sim's tests share: whole pixels as 16.16, a
// landscape pixel, the unported parts a match noted, sprites that animate at
// once, and a word of a weapon's table.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/weapon_def.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace wh::sim::testing {

[[nodiscard]] inline math::Fixed px(std::int32_t whole) { return math::Fixed::from_int(whole); }

[[nodiscard]] inline bool solid_at(const MatchState& state, std::int32_t x, std::int32_t y) {
    const CollisionMask& mask = state.landscape.mask;
    const std::size_t at = (static_cast<std::size_t>(y) * mask.stride) + static_cast<std::size_t>(x / 8);
    return ((mask.rows[at] >> (x % 8)) & 1) != 0;
}

// Whether the match noted `part` as not ported yet.
[[nodiscard]] inline bool noted(const MatchState& state, std::string_view part) {
    return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
}

// Every sprite animates at one frame a frame, so an animation a state
// starts plays at once.
inline void time_sprites(MatchState& state) {
    for (auto& timing : state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }
}

// The dword at byte `offset` of the weapon's table entry.
inline void put_word(WeaponDef& weapon, std::size_t offset, std::int32_t value) {
    std::memcpy(reinterpret_cast<std::uint8_t*>(&weapon) + offset, &value, sizeof(value));
}

}  // namespace wh::sim::testing
