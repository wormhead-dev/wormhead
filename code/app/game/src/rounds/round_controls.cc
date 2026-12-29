// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_controls.hh>

#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>
#include <optional>
#include <utility>

namespace wh::game {

namespace {

const sim::Team* find_team(const sim::MatchState& match, std::int32_t team_number) {
    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && team->block.team == team_number) {
            return team;
        }
    }

    return nullptr;
}

}  // namespace

controls::RecordedInput round_controls(const sim::MatchState& match, controls::ActionLog log, std::int32_t team,
                                       std::int32_t panel_line_height, const controls::RecordedInput* kept) {
    if (kept != nullptr) {
        controls::RecordedInput controls = *kept;
        controls.restart(std::move(log));
        return controls;
    }

    const sim::Team* found = find_team(match, team);
    const std::optional<std::int32_t> player = found != nullptr ? std::optional(found->block.player) : std::nullopt;
    controls::RecordedInput controls(std::move(log), team, player, true, true);
    controls.input().set_panel_line_height(panel_line_height);
    if (found != nullptr && found->block.has_turn != 0) {
        controls.input().on_event(sim::TurnStarts{.team = team});
    }

    return controls;
}

RoundOpening::RoundOpening(const sim::MatchState& match, std::uint8_t teams)
    : gated_(sim::rounds_gated(match))
    , teams_(teams) {}

void RoundOpening::leave_out(std::int32_t team) {
    if (team >= 1 && std::cmp_less_equal(team, sim::SIMULTANEOUS_TEAM_SLOTS)) {
        teams_ = static_cast<std::uint8_t>(teams_ & ~(1U << static_cast<std::uint32_t>(team - 1)));
    }
}

bool RoundOpening::holds(const sim::MatchState& match, std::vector<sim::Command>& commands) {
    if (opened(match)) {
        return false;
    }

    if (!asked_ && sim::round_waiting(match)) {
        commands.push_back(sim::open_round(teams_));
        asked_ = true;
    }

    return true;
}

bool RoundOpening::opened(const sim::MatchState& match) const {
    return !gated_ || (asked_ && match.round_gate.phase == sim::RoundGatePhase::PASSED);
}

bool RoundOpening::over(const sim::MatchState& match) const { return asked_ && sim::round_waiting(match); }

}  // namespace wh::game
