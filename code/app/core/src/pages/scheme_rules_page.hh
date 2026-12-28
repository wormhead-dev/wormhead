// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/wormhead_rules.hh>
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
#include <variant>

namespace wh::app {

// The data model the scheme's rules page (pages/scheme-rules.rml) reads.
inline constexpr std::string_view SCHEME_RULES_MODEL = "rules";

// The section shown on pages/scheme-rules.rml: one of WA's rule groups, or
// WORMHEAD_SECTION when the WORMHEAD tab is shown.
struct WormheadSection {
    bool operator==(const WormheadSection&) const = default;
};

using RulesSection = std::variant<match_setup::RuleGroup, WormheadSection>;
inline constexpr RulesSection WORMHEAD_SECTION = WormheadSection{};

// The text a rule's stepper shows for the value its control shows
// (match_setup::shown_scheme_rule): "45 s", "15 min", "Random", "20 %"...
[[nodiscard]] std::string rule_text(match_setup::SchemeRule rule, std::int32_t shown);

// The WORMHEAD rules on the WORMHEAD tab, in page order. Turn mode, which a
// match plays, is first: the tab's first row always shows.
enum class WormheadRule : std::uint8_t {
    TURN_MODE,
    TURN_END,
    GAME_MODE,
    GHOST_WORMS,
    CRATE_BEFORE_ATTACK,
    ATTACK_FROM_ROPE,
    ATTACK_TARGET,
    FOG_OF_WAR,
    FOG_RADIUS,
    FOG_CELL_SIZE,
    FOG_LINE_OF_SIGHT,
    RISING_WATER,
    WATER_FIRST_TURN,
    WATER_INTERVAL,
    WATER_RISE,
};

// The text the WORMHEAD Turn mode stepper shows.
[[nodiscard]] std::string_view wormhead_turn_mode_text(assets::WormheadTurnMode mode);

// Whether the WORMHEAD tab has a row for the rule in a scheme with `rules`.
// A rule a match of this build plays always has one. A rule no match plays
// yet has one only while the scheme holds it at a value of its own, so that
// it can be put back, and a setting of fog of war or rising water while its
// switch is on.
[[nodiscard]] bool wormhead_rule_shown(const assets::WormheadRules& rules, WormheadRule rule);

// What the page shows of `scheme` with `section` lit: `group` ("game",
// "time", "crates", "objects", "sudden-death", "general" or "wormhead"),
// `scheme_name`, `back_hint`, each WA rule's text by its name (`worm_energy`,
// `no_crate_chance`...) with `<name>_shown`, and each WORMHEAD rule's text
// (`wormhead_game_mode`, `wormhead_turn_mode`..., empty unless `show_wormhead`
// is true) with `<name>_shown`, which is wormhead_rule_shown while
// `show_wormhead` is true. `cards` tells about each shown rule, for the card and the footer:
// its `key` (as `about` names it), its `group`'s name, its `title`, `help`,
// what it does, and its `value`, its text.
[[nodiscard]] rmlui::PageValues scheme_rules_values(const game::MatchScheme& scheme, RulesSection section,
                                                    bool over_lobby = false, bool show_wormhead = false);

// The scheme's tab that shows: one of WA's rule groups, WEAPONS_TAB, or
// WORMHEAD_TAB.
enum class ExtraSchemeTab : std::uint8_t {
    WEAPONS,
    WORMHEAD,
};

using SchemeTab = std::variant<match_setup::RuleGroup, ExtraSchemeTab>;
// The tab of the scheme's weapons (pages/scheme-weapons.rml), after WA's
// rule groups.
inline constexpr SchemeTab WEAPONS_TAB = ExtraSchemeTab::WEAPONS;
// The tab of the scheme's WORMHEAD rules (pages/scheme-rules.rml), after
// WEAPONS when enabled.
inline constexpr SchemeTab WORMHEAD_TAB = ExtraSchemeTab::WORMHEAD;

// The tab corresponding to a section on pages/scheme-rules.rml.
[[nodiscard]] SchemeTab scheme_tab_of(RulesSection section);

// The scheme's tabs as the title line's sections (pages/sections_page.hh):
// WA's rule groups, then WEAPONS, and WORMHEAD when `show_wormhead` is true,
// with `shown` shown.
[[nodiscard]] rmlui::PageValues scheme_tab_sections(SchemeTab shown, bool show_wormhead = false);

// The page's model, and `about`, the name of the lit rule, which the rows
// set as they take the focus, so the footer tells about it. Made once,
// before the page shows.
[[nodiscard]] std::expected<void, std::string> add_scheme_rules_model(rmlui::UI& ui);

// The page shows `scheme`'s rules of `section`, opened over the lobby when
// `over_lobby` is true, including WORMHEAD rules when `show_wormhead` is true.
void show_scheme_rules(rmlui::UI& ui, const game::MatchScheme& scheme, RulesSection section, bool over_lobby = false,
                       bool show_wormhead = false);
// The title line shows the scheme's tabs, `shown` lit, with WORMHEAD when
// `show_wormhead` is true.
void show_scheme_tabs(rmlui::UI& ui, SchemeTab shown, bool show_wormhead = false);

// The id of the section's first row, which is always shown.
[[nodiscard]] std::string first_rule_id(RulesSection section);

// A step of one WA rule.
struct RuleStep {
    match_setup::SchemeRule rule;
    match_setup::StepWay way;

    bool operator==(const RuleStep&) const = default;
};

// The step an action asks for: "rule:", the rule's name ("worm-energy",
// "no-crate-chance"...), then ":up" or ":down". None for any other action.
[[nodiscard]] std::optional<RuleStep> rule_step(std::string_view action);

struct WormheadRuleStep {
    WormheadRule rule;
    match_setup::StepWay way;

    bool operator==(const WormheadRuleStep&) const = default;
};

// The WORMHEAD step an action asks for: "wormhead:", the rule's name
// ("game-mode", "turn-mode", "fog-radius"...), then ":up" or ":down". None for
// any other action.
[[nodiscard]] std::optional<WormheadRuleStep> wormhead_rule_step(std::string_view action);

// Applies one step of a WORMHEAD rule to `scheme`.
void step_wormhead_rule(game::MatchScheme& scheme, WormheadRule rule, match_setup::StepWay way);

// The WA group an action asks for: "rules:group:" and the group's name. None
// for any other action, including "rules:group:wormhead".
[[nodiscard]] std::optional<match_setup::RuleGroup> rules_group_chosen(std::string_view action);

// The section an action asks for: "rules:group:" and a WA group's name or
// "wormhead". None for any other action.
[[nodiscard]] std::optional<RulesSection> rules_section_chosen(std::string_view action);

}  // namespace wh::app
