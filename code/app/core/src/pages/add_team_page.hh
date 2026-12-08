// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Add a team page (pages/add-team.rml) reads.
inline constexpr std::string_view SAVED_TEAMS_MODEL = "saved";

// The id of the row of the saved team at a place in the file: "saved-" and
// the place.
inline constexpr std::string_view SAVED_ROW_ID = "saved-";

// The id of the row that makes a new team in the Team editor, above the
// saved teams' rows.
inline constexpr std::string_view NEW_TEAM_ID = "new-team";

// What the page shows of the `saved` teams, with the match's `teams`, or
// why none could be read: `rows`, a row each in the file's order but for
// the computer teams, which WORMHEAD doesn't play (game::computer_team),
// with its `key` ("t0"), its row's `id` ("saved-0"), both by its place in
// the file, `name`, a `line` for the list (its special weapon, or "Already
// in the match"), its `action` ("saved:0", or empty for a team in the match
// or a full match), whether it is `taken`, `worm_1` to `worm_8`, its
// `weapon`, its points as the lists show them (`points_text`, "270 pts",
// game::team_points), and its points and statistics as WA's team info shows
// them (`info_points`, game::team_info_points; `won`, `drawn`, `lost`,
// `kills` and `team_kills`, game::shown_statistic);
// `count_note` ("7 saved teams · 4 places left in the match", or
// empty with a problem), counting the teams listed, `none` with no team
// listed, `problem`, why the saved teams couldn't be read, or empty,
// `can_edit`, whether the Team editor may open on them, `new_row`, whether
// the row that makes a new team shows, which asks for nothing once the file
// holds the 32 teams the game keeps (`store_full`), and `in_lobby`, false.
// The match's teams name the saved teams by their `slots`.
[[nodiscard]] rmlui::PageValues saved_teams_values(std::span<const assets::Team> saved, const game::MatchTeams& teams,
                                                   std::string_view problem, bool can_edit,
                                                   const game::TeamSlots& slots);
// The same over the lobby of the game the player hosts, which holds the
// `lobby` teams and is full with six: a saved team of the name of one in it
// asks for nothing ("Already in the lobby"); `count_note` counts the lobby's
// places, `can_edit`, `new_row` and `store_full` are false and `in_lobby`
// true.
[[nodiscard]] rmlui::PageValues saved_teams_values(std::span<const assets::Team> saved,
                                                   std::span<const wormnet::LobbyTeamRow> lobby,
                                                   std::string_view problem);

// The place in `saved` of the first team the page lists that isn't in the
// match's `teams` yet, named by their `slots`: the row the page lights as
// its list comes. None when every team listed is in, or none is listed.
[[nodiscard]] std::optional<std::size_t> first_free_team(std::span<const assets::Team> saved,
                                                         const game::MatchTeams& teams, const game::TeamSlots& slots);
// The same over the lobby that holds the `lobby` teams.
[[nodiscard]] std::optional<std::size_t> first_free_team(std::span<const assets::Team> saved,
                                                         std::span<const wormnet::LobbyTeamRow> lobby);

// The page's model with no saved teams, and `lit`, the key of the lit row,
// which the rows set as they take the focus, so the card tells about it.
// Made once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_saved_teams_model(rmlui::UI& ui);

void show_saved_teams(rmlui::UI& ui, std::span<const assets::Team> saved, const game::MatchTeams& teams,
                      std::string_view problem, bool can_edit, const game::TeamSlots& slots);
void show_saved_teams(rmlui::UI& ui, std::span<const assets::Team> saved, std::span<const wormnet::LobbyTeamRow> lobby,
                      std::string_view problem);

// The name of `team`'s special weapon, "None" without one.
[[nodiscard]] std::string weapon_name(const assets::Team& team);

// The saved team a row's action asks to add: "saved:" and its place in the
// file. None for any other action.
[[nodiscard]] std::optional<std::size_t> saved_team_chosen(std::string_view action);

}  // namespace wh::app
