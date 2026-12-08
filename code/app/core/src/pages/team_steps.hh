// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/match_setup/quick_options.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// What a Teams window's controls ask for, Match setup's and the lobby's.
enum class TeamChange : std::uint8_t {
    OPEN,  // a team's row: its controls show, or go when they showed
    COLOUR,  // the open team's steppers
    WORMS,
    HANDICAP,
    REMOVE,  // the open team taken out
};

struct TeamStep {
    TeamChange change = TeamChange::OPEN;
    // The team, for OPEN: Match setup's row, or the lobby's slot.
    std::size_t team = 0;
    match_setup::StepWay way = match_setup::StepWay::UP;

    bool operator==(const TeamStep&) const = default;
};

// What a press on the row of team `team` asks for: "team:" and the number
// and ":open".
[[nodiscard]] std::string team_open_action(std::size_t team);

// The step a Teams control's action asks for: "team:" and a team's number
// and ":open"; "team:" and "colour", "worms" or "handicap", then ":up" or
// ":down"; or "team:remove". None for any other action.
[[nodiscard]] std::optional<TeamStep> team_step(std::string_view action);

// A stepper's way, as its action names it: "up" or "down". None for another
// word.
[[nodiscard]] std::optional<match_setup::StepWay> step_way(std::string_view name);

}  // namespace wh::app
