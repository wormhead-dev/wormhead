// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <match/match_rounds.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Match setup page (pages/match-setup.rml) reads.
inline constexpr std::string_view MATCH_SETUP_MODEL = "match";
// What the Teams window's team rows' ids start with ("team-2").
inline constexpr std::string_view TEAM_ROW_ID = "team-";
// The open team's first stepper, its Colour.
inline constexpr std::string_view OPEN_TEAM_ID = "team-colour";
// What START THE GAME asks for.
inline constexpr std::string_view START_MATCH_ACTION = "match:start";
// What ends an offline match between its rounds: the end screen's End the
// match, and once the match is over, its BACK TO MATCH SETUP.
inline constexpr std::string_view END_MATCH_ACTION = "match:end";

// What the Teams window shows of `teams`, with the team `open` showing its
// colour, worms and handicap: `teams`, a row each, with its `name`, a `line`
// ("3 worms · no handicap"), its `colour` class ("team-0" for red),
// its `action` ("team:0:open"), whether it is `open`, and where Down from it
// goes, `down`; `team_note` ("2 of 6"), `no_teams`, `can_add` while the
// match has room, and where Down from Add a team goes, `add_down`. Down
// from the list's last control goes to the open team's Colour ("#team-colour"),
// and from every other "auto". Then the open team's: `team_open`,
// `open_row`, where Up from its steppers goes ("#team-2", or "auto" with
// none open), `open_name`, `open_colour` ("Red"), `open_worms` ("3"),
// `fewest_worms` and `most_worms` at either end of them, and
// `open_handicap` ("None", "-25% energy" or "+25% energy").
// Between the rounds of an offline match (`rounds`), the rows are read only
// and none opens: each shows its wins (pages/round_banner.hh, team_wins),
// and `team_note` the wins the match needs ("First to 2 wins").
[[nodiscard]] rmlui::PageValues match_teams_values(const game::MatchTeams& teams, std::optional<std::size_t> open,
                                                   const MatchRounds* rounds = nullptr);

// The page's values between the rounds of an offline match of `teams`, as
// the lobby's between an online match's rounds: `between`, `match_over`,
// the page's `title`, "Match setup", "Round 1 over" or "Match over", the
// banner over the teams and the scheme's `match_note`
// (pages/round_banner.hh), the `lock_line` under the map, and the big
// button's `start_text`, `start_action`, `start_long` for its longer
// words, `start_hint` on Y's hint, and `start_help` in the footer: START
// THE GAME, START ROUND 2, or once the match is over BACK TO MATCH SETUP,
// which ends it. Without rounds, Match setup's own.
[[nodiscard]] rmlui::PageValues setup_rounds_values(const MatchRounds* rounds, const game::MatchTeams& teams);

// A name a team record holds, the team's or a worm's, as the pages show it.
[[nodiscard]] std::string name_text(const assets::TeamName& name);
// A saved team's name as the pages show it.
[[nodiscard]] std::string team_name(const assets::Team& team);
// The id of the Teams window's row of team `team` ("team-2").
[[nodiscard]] std::string team_row_id(std::size_t team);

// Match setup's windows, left to right.
enum class SetupWindow : std::uint8_t {
    MAP,
    SCHEME,
    TEAMS,
};

// The windows as the title line's sections (pages/sections_page.hh), with
// `window` shown.
[[nodiscard]] rmlui::PageValues setup_window_sections(SetupWindow window);
// The title line shows the windows, `window` lit.
void show_setup_windows(rmlui::UI& ui, SetupWindow window);

// The window a section's action asks for: "match:window:" and "map",
// "scheme" or "teams". None for any other action.
[[nodiscard]] std::optional<SetupWindow> setup_window_chosen(std::string_view action);

// The page's model, holding `scheme` and whether it is a file to delete
// (pages/scheme_window_page.hh), its window to save or delete closed, no
// teams, and `about`, the name of the lit row, empty: the rows set it as
// they take the focus, so the footer tells about it. Made once, before the
// page shows.
[[nodiscard]] std::expected<void, std::string> add_match_setup_model(rmlui::UI& ui, const game::MatchScheme& scheme);

void show_match_setup(rmlui::UI& ui, const game::MatchScheme& scheme);
void show_match_teams(rmlui::UI& ui, const game::MatchTeams& teams, std::optional<std::size_t> open,
                      const MatchRounds* rounds);
void show_match_rounds(rmlui::UI& ui, const MatchRounds* rounds, const game::MatchTeams& teams);

// What one of the scheme panel's steppers asks for: the scheme itself
// stepped, through the built-ins and the player's own, or one of its quick
// options, and which way.
struct SchemeStep {
    std::optional<match_setup::QuickOption> option;
    match_setup::StepWay way = match_setup::StepWay::UP;

    bool operator==(const SchemeStep&) const = default;
};

// The step a stepper's action asks for: "scheme:" and "pick" or a quick
// option's name, "turn-time", "round-time", "wins", "worm-select",
// "worm-energy" or "placing-worms", then ":up" or ":down". None for any
// other action.
[[nodiscard]] std::optional<SchemeStep> scheme_step(std::string_view action);

}  // namespace wh::app
