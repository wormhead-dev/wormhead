// SPDX-License-Identifier: GPL-3.0-or-later
#include <teams/team_effects.hh>

#include <world/entities.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/state/round_gate.hh>

#include <cstddef>
#include <utility>
#include <variant>

namespace wh::sim {

namespace {

bool has_effect(const MatchState& match, std::int32_t team, std::uint32_t flag) {
    const auto& teams = match.data.teams.teams;
    return team >= 1 && std::cmp_less_equal(team, teams.size()) &&
           (teams[static_cast<std::size_t>(team) - 1].flags & flag) != 0;
}

// Whose object is handled, 0 for nobody's.
std::int32_t handled_team(const MatchState& match) {
    const auto* const node = match.objects.find(match.handled_object);
    if (node == nullptr) {
        return 0;
    }

    if (const auto* const fire = std::get_if<Fire>(&node->kind)) {
        return fire->block.launch.team;
    }

    if (const auto* const strike = std::get_if<AirStrike>(&node->kind)) {
        return strike->block.launch.team;
    }

    return owner_team(match, match.handled_object);
}

}  // namespace

std::int32_t felt_gravity(const MatchState& match) {
    if (!rounds_gated(match) || !has_effect(match, handled_team(match), LOW_GRAVITY_FLAG)) {
        return match.world.water.gravity;
    }

    return match.world.water.gravity / 2;
}

std::int32_t damage_multiplier(const MatchState& match, std::int32_t team) {
    if (!rounds_gated(match)) {
        return static_cast<std::int32_t>(match.data.frame.movement_speed);
    }

    return has_effect(match, team, DOUBLE_DAMAGE_FLAG) ? 2 : 1;
}

}  // namespace wh::sim
