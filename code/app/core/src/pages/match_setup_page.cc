// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/match_setup_page.hh>

#include <match/match_rounds.hh>
#include <pages/match_map_page.hh>
#include <pages/round_banner.hh>
#include <pages/scheme_texts.hh>
#include <pages/scheme_window_page.hh>
#include <pages/sections_page.hh>
#include <pages/team_steps.hh>
#include <pages/team_texts.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/utils/windows_1252.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

using match_setup::QuickOption;

constexpr std::string_view SCHEME_ACTION = "scheme:";
constexpr std::string_view PICK = "pick";
constexpr std::string_view ABOUT = "about";
// Where a key goes by RmlUi's own search.
constexpr std::string_view AUTO_NAVIGATION = "auto";
// The pages' class while a team is open.
constexpr std::string_view TEAM_OPEN_CLASS = "team-open";

constexpr std::string_view WINDOW_ACTION = "match:window:";

// How the title line names a window, and its name in the action that
// shows it.
struct WindowName {
    SetupWindow window;
    std::string_view title;
    std::string_view key;
};

constexpr std::array WINDOW_NAMES{
    WindowName{.window = SetupWindow::MAP, .title = "MAP", .key = "map"},
    WindowName{.window = SetupWindow::SCHEME, .title = "SCHEME", .key = "scheme"},
    WindowName{.window = SetupWindow::TEAMS, .title = "TEAMS", .key = "teams"},
};

// A quick option by its name in the stepper's actions.
struct QuickRow {
    QuickOption option;
    std::string_view action;
};

constexpr std::array<QuickRow, 6> QUICK_ROWS{{
    {.option = QuickOption::TURN_TIME, .action = "turn-time"},
    {.option = QuickOption::ROUND_TIME, .action = "round-time"},
    {.option = QuickOption::WINS, .action = "wins"},
    {.option = QuickOption::WORM_SELECT, .action = "worm-select"},
    {.option = QuickOption::WORM_ENERGY, .action = "worm-energy"},
    {.option = QuickOption::PLACING_WORMS, .action = "placing-worms"},
}};

// The match's teams as the banner reads them, with their wins: none for a
// team past the wins counted.
std::vector<RoundTeam> round_teams(const game::MatchTeams& teams, const MatchRounds& rounds) {
    std::vector<RoundTeam> rows;
    const auto in = teams.teams();
    rows.reserve(in.size());
    for (std::size_t row = 0; row < in.size(); ++row) {
        rows.push_back({.name = team_name(in[row].team),
                        .owner = {},
                        .colour = in[row].alliance,
                        .wins = row < rounds.wins.size() ? rounds.wins[row] : 0});
    }

    return rows;
}

// The big button's words and what it asks: the next round's start, or once
// the match is over back to Match setup.
struct StartButton {
    std::string text;
    std::string hint;
    std::string help;
    std::string_view action;
};

StartButton start_button(const MatchRounds* rounds) {
    if (rounds == nullptr) {
        return {.text = "START THE GAME",
                .hint = "Start the game",
                .help = "The match starts with these teams, on this map, by this scheme.",
                .action = START_MATCH_ACTION};
    }

    if (rounds->played.match_over) {
        return {.text = "BACK TO MATCH SETUP",
                .hint = {},
                .help = "Every team's wins are cleared, and Match setup opens for the next match.",
                .action = END_MATCH_ACTION};
    }

    const std::int32_t next = rounds->played.count + 1;
    return {.text = std::format("START ROUND {}", next),
            .hint = std::format("Start round {}", next),
            .help = std::format("Round {} starts with these teams, on this map, by this scheme.", next),
            .action = START_MATCH_ACTION};
}

}  // namespace

std::expected<void, std::string> add_match_setup_model(rmlui::UI& ui, const game::MatchScheme& scheme) {
    rmlui::PageValues values = scheme_values(scheme);
    values.merge(scheme_file_values(scheme));
    values.merge(scheme_window_values(std::nullopt));
    values.merge(match_teams_values(game::MatchTeams(), std::nullopt));
    values.merge(setup_rounds_values(nullptr, game::MatchTeams()));
    values.merge(match_map_values(nullptr));
    values.merge(map_kind_values(game::seeded_map(0)));
    values.emplace(ABOUT, std::string());
    return ui.add_model(MATCH_SETUP_MODEL, values);
}

void show_match_setup(rmlui::UI& ui, const game::MatchScheme& scheme) {
    rmlui::PageValues values = scheme_values(scheme);
    values.merge(scheme_file_values(scheme));
    for (const auto& [name, value] : values) {
        if (const auto set = ui.set_value(MATCH_SETUP_MODEL, name, value); !set) {
            spdlog::error("Match setup can't show {}: {}", name, set.error());
        }
    }
}

rmlui::PageValues setup_window_sections(SetupWindow window) {
    rmlui::PageRows rows;
    for (const WindowName& named : WINDOW_NAMES) {
        rows.push_back({{"title", std::string(named.title)},
                        {"action", std::format("{}{}", WINDOW_ACTION, named.key)},
                        {"shown", named.window == window}});
    }

    return {{"sections", std::move(rows)}, {"has_sections", true}};
}

void show_setup_windows(rmlui::UI& ui, SetupWindow window) {
    for (const auto& [name, value] : setup_window_sections(window)) {
        if (const auto set = ui.set_value(SECTIONS_MODEL, name, value); !set) {
            spdlog::error("the title line can't show Match setup's {}: {}", name, set.error());
        }
    }
}

std::optional<SetupWindow> setup_window_chosen(std::string_view action) {
    if (!action.starts_with(WINDOW_ACTION)) {
        return std::nullopt;
    }

    const auto named = std::ranges::find(WINDOW_NAMES, action.substr(WINDOW_ACTION.size()), &WindowName::key);
    if (named == WINDOW_NAMES.end()) {
        return std::nullopt;
    }

    return named->window;
}

std::optional<SchemeStep> scheme_step(std::string_view action) {
    if (!action.starts_with(SCHEME_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(SCHEME_ACTION.size());
    const std::size_t colon = named.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }

    const std::optional<match_setup::StepWay> way = step_way(named.substr(colon + 1));
    if (!way) {
        return std::nullopt;
    }

    const std::string_view which = named.substr(0, colon);
    if (which == PICK) {
        return SchemeStep{.option = std::nullopt, .way = *way};
    }

    const auto row = std::ranges::find(QUICK_ROWS, which, &QuickRow::action);
    if (row == QUICK_ROWS.end()) {
        return std::nullopt;
    }

    return SchemeStep{.option = row->option, .way = *way};
}

std::string name_text(const assets::TeamName& name) {
    // Up to its terminator, and no further than the most it holds.
    const auto held = std::span(name).first(assets::TEAM_NAME_SIZE - 1);
    const auto end = std::ranges::find(held, std::uint8_t{0});
    return utils::utf8_from_windows_1252(std::span<const std::uint8_t>(held.begin(), end));
}

std::string team_name(const assets::Team& team) { return name_text(team.name); }

std::string team_row_id(std::size_t team) { return std::format("{}{}", TEAM_ROW_ID, team); }

rmlui::PageValues match_teams_values(const game::MatchTeams& teams, std::optional<std::size_t> open,
                                     const MatchRounds* rounds) {
    const auto in = teams.teams();
    if (rounds != nullptr || (open && *open >= in.size())) {
        open.reset();
    }

    const std::vector<RoundTeam> round_rows =
        rounds != nullptr ? round_teams(teams, *rounds) : std::vector<RoundTeam>();

    // Down from the list's last control, a row or Add a team, goes to the
    // open team's steppers.
    // The search can't reach them from a list that scrolls.
    const std::string past_rows = open ? std::format("#{}", OPEN_TEAM_ID) : std::string(AUTO_NAVIGATION);
    rmlui::PageRows rows;
    for (std::size_t row = 0; row < in.size(); ++row) {
        const match_setup::LiveTeam& team = in[row];
        const bool last = row + 1 == in.size() && teams.full();
        rmlui::PageFields fields{
            {"name", team_name(team.team)},
            {"line", std::format("{} · {}", worms_text(team.worm_count), handicap_line(team.handicap))},
            {"colour", std::format("team-{}", team.alliance)},
            {"action", rounds != nullptr ? std::string() : team_open_action(row)},
            {"open", open == row},
            {"down", last ? past_rows : std::string(AUTO_NAVIGATION)}};
        fields.merge(
            team_wins(rounds != nullptr ? &rounds->played : nullptr, rounds != nullptr ? &round_rows[row] : nullptr));
        rows.push_back(std::move(fields));
    }

    rmlui::PageValues values{
        {"teams", std::move(rows)},
        {"team_note", rounds != nullptr ? wins_note(rounds->played.needed)
                                        : std::format("{} of {}", in.size(), match_setup::LIVE_TEAM_SLOTS)},
        {"no_teams", in.empty()},
        {"can_add", !teams.full()},
        {"team_open", open.has_value()},
        {"add_down", past_rows},
        {"open_row", std::string(AUTO_NAVIGATION)},
        {"open_name", std::string()},
        {"open_colour", std::string()},
        {"open_worms", std::string()},
        {"fewest_worms", false},
        {"most_worms", false},
        {"open_handicap", std::string()},
    };
    if (open) {
        const match_setup::LiveTeam& team = in[*open];
        values["open_row"] = std::format("#{}", team_row_id(*open));
        values["open_name"] = team_name(team.team);
        values["open_colour"] = std::string(colour_name(team.alliance));
        values["open_worms"] = std::to_string(team.worm_count);
        values["fewest_worms"] = team.worm_count <= 1;
        values["most_worms"] = team.worm_count >= game::MOST_WORMS;
        values["open_handicap"] = std::string(handicap_text(team.handicap));
    }

    return values;
}

void show_match_teams(rmlui::UI& ui, const game::MatchTeams& teams, std::optional<std::size_t> open,
                      const MatchRounds* rounds) {
    ui.set_page_class(TEAM_OPEN_CLASS, rounds == nullptr && open.has_value() && *open < teams.teams().size());
    for (const auto& [name, value] : match_teams_values(teams, open, rounds)) {
        if (const auto set = ui.set_value(MATCH_SETUP_MODEL, name, value); !set) {
            spdlog::error("Match setup can't show {}: {}", name, set.error());
        }
    }
}

rmlui::PageValues setup_rounds_values(const MatchRounds* rounds, const game::MatchTeams& teams) {
    StartButton start = start_button(rounds);
    rmlui::PageValues values{{"between", rounds != nullptr},
                             {"match_over", rounds != nullptr && rounds->played.match_over},
                             {"start_text", std::move(start.text)},
                             {"start_hint", std::move(start.hint)},
                             {"start_help", std::move(start.help)},
                             {"start_action", std::string(start.action)},
                             {"start_long", rounds != nullptr && rounds->played.match_over}};
    if (rounds == nullptr) {
        values.merge(rmlui::PageValues{{"title", std::string("Match setup")},
                                       {"banner_title", std::string()},
                                       {"banner_line", std::string()},
                                       {"banner_score", std::string()},
                                       {"banner_score_note", std::string()},
                                       {"banner_colour", std::string()},
                                       {"banner_won", false},
                                       {"match_note", std::string()},
                                       {"lock_line", std::string()}});
        return values;
    }

    values.emplace("lock_line", rounds->played.match_over
                                    ? std::string("Teams, scheme and map open again for the next match.")
                                    : std::string("Teams, scheme and map stay as they are until the match is over."));
    values.merge(banner_values(rounds->played, round_teams(teams, *rounds)));
    return values;
}

void show_match_rounds(rmlui::UI& ui, const MatchRounds* rounds, const game::MatchTeams& teams) {
    for (const auto& [name, value] : setup_rounds_values(rounds, teams)) {
        if (const auto set = ui.set_value(MATCH_SETUP_MODEL, name, value); !set) {
            spdlog::error("Match setup can't show {}: {}", name, set.error());
        }
    }
}

}  // namespace wh::app
