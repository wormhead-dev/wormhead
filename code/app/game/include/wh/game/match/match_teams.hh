// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace wh::game {

// The teams' colours, which are their alliances: red, blue, green, yellow,
// magenta and cyan.
inline constexpr std::int8_t TEAM_COLOURS = 6;
inline constexpr std::int8_t MOST_WORMS = 8;
// A team's handicap takes a quarter of its worms' energy off, or adds it.
inline constexpr std::int8_t LEAST_HANDICAP = -1;
inline constexpr std::int8_t MOST_HANDICAP = 1;

// Whether `team` is a computer team, one WA's lobby takes as a computer
// player (Team::lobby_player below zero). WORMHEAD plays no computer team:
// the menu lists none and a match takes none.
[[nodiscard]] bool computer_team(const assets::Team& team);

// The teams Match setup puts in the match, from the saved teams, as WA's
// lobby holds them: six at most, each saved team once, and no computer team.
class MatchTeams {
public:
    [[nodiscard]] std::span<const match_setup::LiveTeam> teams() const { return teams_; }

    [[nodiscard]] bool full() const { return teams_.size() >= match_setup::LIVE_TEAM_SLOTS; }

    // Whether the saved team at `store_index` is in.
    [[nodiscard]] bool has(std::int8_t store_index) const;

    // The saved team at `store_index` goes in last, as WA's lobby adds one: in
    // the first colour no team has, with three worms and no handicap. False
    // when the match is full, the team is in already or it is a computer team.
    bool add(const assets::Team& team, std::int8_t store_index);
    void remove(std::size_t team);
    // The saved team at `store_index`, saved again as `team`: the match's copy
    // of it, if it is in, takes its names and the rest, and keeps its
    // colour, worms and handicap.
    void saved_again(std::int8_t store_index, const assets::Team& team);

    // The team's colour and handicap go round at either end, as the lobby's
    // buttons do; its worms stop at 1 and at 8.
    void step_colour(std::size_t team, match_setup::StepWay way);
    void step_worms(std::size_t team, match_setup::StepWay way);
    void step_handicap(std::size_t team, match_setup::StepWay way);

    bool operator==(const MatchTeams&) const = default;

private:
    std::vector<match_setup::LiveTeam> teams_;
};

// The teams saved in a game folder, and whether one of them can be saved
// back (TeamStore): not while the file holds bytes the game itself drops as
// it saves.
struct SavedTeams {
    std::vector<assets::Team> teams;
    bool can_save = true;
    // Whether the file is there (TeamStore::found).
    bool found = true;
};

// The teams saved in `game_folder`'s User\Teams\WG.WGT, in its order, as
// TeamStore::read reads them: none when there is no such file, and why for
// one WA can't read.
[[nodiscard]] std::expected<SavedTeams, std::string> read_saved_teams(const std::filesystem::path& game_folder);

}  // namespace wh::game
