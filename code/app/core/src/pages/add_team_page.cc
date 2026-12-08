// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/add_team_page.hh>

#include <pages/match_setup_page.hh>
#include <pages/weapon_names.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/game/teams/team_statistics.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view SAVED_ACTION = "saved:";

// The statistics a team's card shows, each by its field, in the order WA's team
// info shows them.
constexpr std::array<std::pair<std::string_view, assets::TeamStatistic>, assets::TEAM_STATISTIC_COUNT> SHOWN_STATISTICS{
    {
        {"won", assets::TeamStatistic::GAMES_WON},
        {"drawn", assets::TeamStatistic::GAMES_DRAWN},
        {"lost", assets::TeamStatistic::GAMES_LOST},
        {"kills", assets::TeamStatistic::KILLS},
        {"team_kills", assets::TeamStatistic::KILLED},
    }};

std::string count_text(std::size_t count, std::string_view one, std::string_view many) {
    return count == 1 ? std::format("1 {}", one) : std::format("{} {}", count, many);
}

// A team's row: `refused` says why it can't go in, empty when it can.
rmlui::PageFields row_of(const assets::Team& team, std::size_t place, std::string_view refused, bool full) {
    const bool taken = !refused.empty();
    std::string weapon = weapon_name(team);

    rmlui::PageFields row{
        {"key", std::format("t{}", place)},
        {"id", std::format("{}{}", SAVED_ROW_ID, place)},
        {"name", team_name(team)},
        {"line", taken ? std::string(refused) : weapon},
        {"action", taken || full ? std::string() : std::format("{}{}", SAVED_ACTION, place)},
        {"taken", taken},
        {"weapon", std::move(weapon)},
        {"points_text", std::format("{} pts", game::team_points(team))},
        {"info_points", std::format("{}", game::team_info_points(team))},
    };
    for (const auto& [field, statistic] : SHOWN_STATISTICS) {
        row.emplace(field, std::format("{}", game::shown_statistic(team, statistic)));
    }

    for (std::size_t worm = 0; worm < assets::TEAM_WORM_COUNT; ++worm) {
        row.emplace(std::format("worm_{}", worm + 1), name_text(team.worm_names.at(worm)));
    }

    return row;
}

// Whether the saved team at `place` is in the match already: the match's
// teams name the saved teams by their `slots`.
bool in_match(const game::MatchTeams& teams, const game::TeamSlots& slots, std::size_t place) {
    return teams.has(slots.slot(place));
}

// Whether a team of `team`'s name is in the lobby already.
bool in_lobby(std::span<const wormnet::LobbyTeamRow> lobby, const assets::Team& team) {
    const std::string name = team_name(team);
    return std::ranges::any_of(lobby, [&name](const wormnet::LobbyTeamRow& row) { return row.name == name; });
}

// The place of the first saved team listed, not a computer team, that
// `taken` doesn't say is in already.
template <std::predicate<std::size_t> Taken>
std::optional<std::size_t> first_free(std::span<const assets::Team> saved, Taken taken) {
    for (std::size_t place = 0; place < saved.size(); ++place) {
        if (!game::computer_team(saved[place]) && !taken(place)) {
            return place;
        }
    }

    return std::nullopt;
}

std::string count_note(std::size_t saved, std::size_t left, std::string_view where, std::string_view problem) {
    // Nothing to count in a file that can't be read.
    if (!problem.empty()) {
        return {};
    }

    return std::format("{} · {} left in {}", count_text(saved, "saved team", "saved teams"),
                       count_text(left, "place", "places"), where);
}

void show(rmlui::UI& ui, const rmlui::PageValues& values) {
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(SAVED_TEAMS_MODEL, name, value); !set) {
            spdlog::error("Add a team can't show {}: {}", name, set.error());
        }
    }
}

}  // namespace

std::string weapon_name(const assets::Team& team) {
    const auto weapon = team.weapon();
    return weapon ? std::string(scheme_weapon_name(scheme_weapon_of(*weapon))) : std::string("None");
}

rmlui::PageValues saved_teams_values(std::span<const assets::Team> saved, const game::MatchTeams& teams,
                                     std::string_view problem, bool can_edit, const game::TeamSlots& slots) {
    rmlui::PageRows rows;
    for (std::size_t place = 0; place < saved.size(); ++place) {
        if (game::computer_team(saved[place])) {
            continue;
        }

        const bool taken = in_match(teams, slots, place);
        rows.push_back(row_of(saved[place], place, taken ? "Already in the match" : "", teams.full()));
    }

    const std::size_t left = match_setup::LIVE_TEAM_SLOTS - teams.teams().size();
    const std::size_t listed = rows.size();
    // The game's team store has 32 places.
    const bool store_full = saved.size() >= assets::MAX_STORED_TEAMS;
    return {
        {"rows", std::move(rows)},  {"count_note", count_note(listed, left, "the match", problem)},
        {"none", listed == 0},      {"problem", std::string(problem)},
        {"can_edit", can_edit},     {"new_row", can_edit && problem.empty()},
        {"store_full", store_full}, {"in_lobby", false},
    };
}

rmlui::PageValues saved_teams_values(std::span<const assets::Team> saved, std::span<const wormnet::LobbyTeamRow> lobby,
                                     std::string_view problem) {
    const std::size_t left = protocol::lobby::TEAM_SLOTS - std::min(lobby.size(), protocol::lobby::TEAM_SLOTS);
    rmlui::PageRows rows;
    for (std::size_t place = 0; place < saved.size(); ++place) {
        if (game::computer_team(saved[place])) {
            continue;
        }

        const bool in = in_lobby(lobby, saved[place]);
        rows.push_back(row_of(saved[place], place, in ? "Already in the lobby" : "", left == 0));
    }

    const std::size_t listed = rows.size();
    return {
        {"rows", std::move(rows)}, {"count_note", count_note(listed, left, "the lobby", problem)},
        {"none", listed == 0},     {"problem", std::string(problem)},
        {"can_edit", false},       {"new_row", false},
        {"store_full", false},     {"in_lobby", true},
    };
}

std::optional<std::size_t> first_free_team(std::span<const assets::Team> saved, const game::MatchTeams& teams,
                                           const game::TeamSlots& slots) {
    return first_free(saved, [&](std::size_t place) { return in_match(teams, slots, place); });
}

std::optional<std::size_t> first_free_team(std::span<const assets::Team> saved,
                                           std::span<const wormnet::LobbyTeamRow> lobby) {
    return first_free(saved, [&](std::size_t place) { return in_lobby(lobby, saved[place]); });
}

std::expected<void, std::string> add_saved_teams_model(rmlui::UI& ui) {
    rmlui::PageValues values = saved_teams_values({}, game::MatchTeams(), {}, true, game::TeamSlots());
    values.emplace("lit", std::string());
    return ui.add_model(SAVED_TEAMS_MODEL, values);
}

void show_saved_teams(rmlui::UI& ui, std::span<const assets::Team> saved, const game::MatchTeams& teams,
                      std::string_view problem, bool can_edit, const game::TeamSlots& slots) {
    show(ui, saved_teams_values(saved, teams, problem, can_edit, slots));
}

void show_saved_teams(rmlui::UI& ui, std::span<const assets::Team> saved, std::span<const wormnet::LobbyTeamRow> lobby,
                      std::string_view problem) {
    show(ui, saved_teams_values(saved, lobby, problem));
}

std::optional<std::size_t> saved_team_chosen(std::string_view action) {
    if (!action.starts_with(SAVED_ACTION)) {
        return std::nullopt;
    }

    const std::string_view number = action.substr(SAVED_ACTION.size());
    std::size_t place = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), place);
    if (number.empty() || error != std::errc() || end != number.data() + number.size()) {
        return std::nullopt;
    }

    return place;
}

}  // namespace wh::app
