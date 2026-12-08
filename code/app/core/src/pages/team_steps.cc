// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_steps.hh>

#include <wh/match_setup/quick_options.hh>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::app {

namespace {

constexpr std::string_view TEAM_ACTION = "team:";
constexpr std::string_view OPEN = "open";
constexpr std::string_view REMOVE = "remove";

struct NamedChange {
    std::string_view name;
    TeamChange change;
};

constexpr std::array<NamedChange, 3> TEAM_STEPPERS{{
    {.name = "colour", .change = TeamChange::COLOUR},
    {.name = "worms", .change = TeamChange::WORMS},
    {.name = "handicap", .change = TeamChange::HANDICAP},
}};

}  // namespace

std::string team_open_action(std::size_t team) { return std::format("{}{}:{}", TEAM_ACTION, team, OPEN); }

std::optional<TeamStep> team_step(std::string_view action) {
    if (!action.starts_with(TEAM_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(TEAM_ACTION.size());
    if (named == REMOVE) {
        return TeamStep{.change = TeamChange::REMOVE, .team = 0, .way = match_setup::StepWay::UP};
    }

    const std::size_t colon = named.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view which = named.substr(0, colon);
    const std::string_view rest = named.substr(colon + 1);
    if (rest == OPEN) {
        std::size_t row = 0;
        const auto [end, error] = std::from_chars(which.data(), which.data() + which.size(), row);
        if (error != std::errc() || end != which.data() + which.size() || which.empty()) {
            return std::nullopt;
        }

        return TeamStep{.change = TeamChange::OPEN, .team = row, .way = match_setup::StepWay::UP};
    }

    const auto stepper = std::ranges::find(TEAM_STEPPERS, which, &NamedChange::name);
    const std::optional<match_setup::StepWay> way = step_way(rest);
    if (stepper == TEAM_STEPPERS.end() || !way) {
        return std::nullopt;
    }

    return TeamStep{.change = stepper->change, .team = 0, .way = *way};
}

std::optional<match_setup::StepWay> step_way(std::string_view name) {
    if (name == "up") {
        return match_setup::StepWay::UP;
    }

    if (name == "down") {
        return match_setup::StepWay::DOWN;
    }

    return std::nullopt;
}

}  // namespace wh::app
