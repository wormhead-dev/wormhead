// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/match_teams.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/team_store.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

namespace wh::game {

namespace {

// `value` a step `way` within `least` to `most`, going round or stopping.
std::int8_t stepped(std::int8_t value, match_setup::StepWay way, std::int8_t least, std::int8_t most, bool wrap) {
    const int step = way == match_setup::StepWay::UP ? 1 : -1;
    const int next = value + step;
    if (next > most) {
        return wrap ? least : most;
    }

    if (next < least) {
        return wrap ? most : least;
    }

    return static_cast<std::int8_t>(next);
}

}  // namespace

bool MatchTeams::has(std::int8_t store_index) const {
    return std::ranges::contains(teams_, store_index, &match_setup::LiveTeam::store_index);
}

bool computer_team(const assets::Team& team) { return team.lobby_player() < 0; }

bool MatchTeams::add(const assets::Team& team, std::int8_t store_index) {
    if (full() || has(store_index) || computer_team(team)) {
        return false;
    }

    // Six colours and at most five teams in.
    std::array<bool, TEAM_COLOURS> used{};
    for (const match_setup::LiveTeam& in : teams_) {
        used.at(static_cast<std::size_t>(in.alliance)) = true;
    }

    const auto free = std::ranges::find(used, false);
    teams_.push_back({.team = team,
                      .store_index = store_index,
                      .alliance = static_cast<std::int8_t>(std::distance(used.begin(), free)),
                      .worm_count = match_setup::LOBBY_WORM_COUNT,
                      .handicap = 0});
    return true;
}

void MatchTeams::remove(std::size_t team) {
    if (team < teams_.size()) {
        teams_.erase(teams_.begin() + static_cast<std::ptrdiff_t>(team));
    }
}

void MatchTeams::saved_again(std::int8_t store_index, const assets::Team& team) {
    const auto in = std::ranges::find(teams_, store_index, &match_setup::LiveTeam::store_index);
    if (in != teams_.end()) {
        in->team = team;
    }
}

void MatchTeams::step_colour(std::size_t team, match_setup::StepWay way) {
    std::int8_t& colour = teams_.at(team).alliance;
    colour = stepped(colour, way, 0, TEAM_COLOURS - 1, true);
}

void MatchTeams::step_worms(std::size_t team, match_setup::StepWay way) {
    std::int8_t& worms = teams_.at(team).worm_count;
    worms = stepped(worms, way, 1, MOST_WORMS, false);
}

void MatchTeams::step_handicap(std::size_t team, match_setup::StepWay way) {
    std::int8_t& handicap = teams_.at(team).handicap;
    handicap = stepped(handicap, way, LEAST_HANDICAP, MOST_HANDICAP, true);
}

std::expected<SavedTeams, std::string> read_saved_teams(const std::filesystem::path& game_folder) {
    const auto store = TeamStore::read(game_folder);
    if (!store) {
        return std::unexpected(store.error());
    }

    const auto teams = store->teams();
    return SavedTeams{.teams = std::vector<assets::Team>(teams.begin(), teams.end()),
                      .can_save = store->can_save(),
                      .found = store->found()};
}

}  // namespace wh::game
