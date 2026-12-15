// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the scheme's rules page (pages/scheme-rules.rml) reads.
inline constexpr std::string_view SCHEME_RULES_MODEL = "rules";

// The text a rule's stepper shows for the value its control shows
// (match_setup::shown_scheme_rule): "45 s", "15 min", "Random", "20 %"...
[[nodiscard]] std::string rule_text(match_setup::SchemeRule rule, std::int32_t shown);

// What the page shows of `scheme` with the `group` lit: `group` ("game",
// "time", "crates", "objects", "sudden-death" or "general"),
// `scheme_name`, `back_hint`, and each rule's text by its name (`worm_energy`,
// `no_crate_chance`...), with `<name>_shown`, whether its control shows.
// `cards` tells about each rule, for the card and the footer: its `key`
// (as `about` names it), its `group`'s name, its `title`, `help`, what it
// does, and its `value`, its text.
[[nodiscard]] rmlui::PageValues scheme_rules_values(const game::MatchScheme& scheme, match_setup::RuleGroup group,
                                                    bool over_lobby = false);

// The scheme's tab that shows: one of its rules' groups, or WEAPONS_TAB.
using SchemeTab = std::optional<match_setup::RuleGroup>;
// The tab of the scheme's weapons (pages/scheme-weapons.rml), after the
// groups.
inline constexpr SchemeTab WEAPONS_TAB = std::nullopt;

// The scheme's tabs as the title line's sections (pages/sections_page.hh):
// its rules' groups, then WEAPONS, with `shown` shown.
[[nodiscard]] rmlui::PageValues scheme_tab_sections(SchemeTab shown);

// The page's model, and `about`, the name of the lit rule, which the rows
// set as they take the focus, so the footer tells about it. Made once,
// before the page shows.
[[nodiscard]] std::expected<void, std::string> add_scheme_rules_model(rmlui::UI& ui);

// The page shows `scheme`'s rules of `group`, opened over the lobby when
// `over_lobby` is true.
void show_scheme_rules(rmlui::UI& ui, const game::MatchScheme& scheme, match_setup::RuleGroup group,
                       bool over_lobby = false);
// The title line shows the scheme's tabs, `shown` lit.
void show_scheme_tabs(rmlui::UI& ui, SchemeTab shown);

// The id of the group's first row, which is always shown.
[[nodiscard]] std::string first_rule_id(match_setup::RuleGroup group);

// A step of one rule.
struct RuleStep {
    match_setup::SchemeRule rule;
    match_setup::StepWay way;

    bool operator==(const RuleStep&) const = default;
};

// The step an action asks for: "rule:", the rule's name ("worm-energy",
// "no-crate-chance"...), then ":up" or ":down". None for any other action.
[[nodiscard]] std::optional<RuleStep> rule_step(std::string_view action);

// The group an action asks for: "rules:group:" and the group's name. None
// for any other action.
[[nodiscard]] std::optional<match_setup::RuleGroup> rules_group_chosen(std::string_view action);

}  // namespace wh::app
