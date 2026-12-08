// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's gates: what the match decides about the land the
// generator builds. wh-assets' land builder takes the same numbers as plain
// values (assets::LandLimits); the glue copies them across.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

#include <cstdint>
#include <optional>

namespace wh::sim::setup {

struct LandLimits {
    // The clamp: a water percent above the cap, compared unsigned, becomes
    // the cap, or 0 when it is negative. 50 below logic 72 when the
    // recording came from a peer older than build 29; none otherwise.
    std::optional<std::int32_t> water_percent_cap;
    // The gate (again): 300 at logic 59 and up with more than 18 worms in
    // the team selectors, or at logic 58 and up for scheme byte 0x11 of 8
    // and up or SettingsBlock::placed_objects neither 0 nor 8; otherwise 32.
    std::uint16_t spawn_limit = 32;
    // From logic 72, with the gate closed, an island's spawn quota above 32
    // is its limit.
    bool quota_raises_spawn_limit = false;

    friend bool operator==(const LandLimits&, const LandLimits&) = default;
};

// The gates on the globals the pre-match leaves: the settings block, the
// active scheme and the request's team selectors, summed.
[[nodiscard]] LandLimits land_limits(const MatchRequest& request, const PreMatch& match);

}  // namespace wh::sim::setup
