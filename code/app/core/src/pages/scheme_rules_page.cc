// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_rules_page.hh>

#include <pages/sections_page.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/menu/menu_action.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace wh::app {

namespace {

using match_setup::RuleGroup;
using match_setup::SchemeRule;

constexpr std::string_view RULE_ACTION = "rule:";
constexpr std::string_view WORMHEAD_ACTION = "wormhead:";
constexpr std::string_view GROUP_ACTION = "rules:group:";
// The scheme's weapons, after WA's rule groups, and WORMHEAD rules after
// WEAPONS when enabled.
constexpr std::string_view WEAPONS_TITLE = "WEAPONS";
constexpr std::string_view WORMHEAD_KEY = "wormhead";
constexpr std::string_view WORMHEAD_TITLE = "WORMHEAD";
constexpr std::string_view WORMHEAD_TURN_MODE_ACTION = "turn-mode";
constexpr std::string_view WORMHEAD_TURN_MODE_KEY = "wormhead-turn-mode";
constexpr std::string_view WORMHEAD_TURN_MODE_HELP =
    "Sequential: teams take turns one at a time. Simultaneous: every team plays in the same turn window (online "
    "WORMHEAD lobbies only).";
constexpr std::string_view RULE_ID = "rule-";

struct RuleName {
    SchemeRule rule;
    // Its name in the actions and ids,
    std::string_view action;
    // in the model,
    std::string_view value;
    // and on its row, over what it does.
    std::string_view title;
    std::string_view help;
};

constexpr std::array<RuleName, match_setup::SCHEME_RULES.size()> RULE_NAMES{{
    {.rule = SchemeRule::WORM_ENERGY,
     .action = "worm-energy",
     .value = "worm_energy",
     .title = "Worm energy",
     .help = "How much energy each worm starts with."},
    {.rule = SchemeRule::WINS,
     .action = "wins",
     .value = "wins",
     .title = "Wins needed",
     .help = "How many rounds a team must win to take the match."},
    {.rule = SchemeRule::WORM_SELECT,
     .action = "worm-select",
     .value = "worm_select",
     .title = "Worm select",
     .help = "Off: the worms take turns in order. On: players choose the worm that moves each turn. Random: the game "
             "picks it."},
    {.rule = SchemeRule::PLACING_WORMS,
     .action = "placing-worms",
     .value = "placing_worms",
     .title = "Placing worms",
     .help = "Whether players place their worms on the map as the match starts."},
    {.rule = SchemeRule::ARTILLERY_MODE,
     .action = "artillery-mode",
     .value = "artillery_mode",
     .title = "Artillery mode",
     .help = "On: worms can aim and fire but not move."},
    {.rule = SchemeRule::STOCKPILING,
     .action = "stockpiling",
     .value = "stockpiling",
     .title = "Stockpiling",
     .help = "On: weapons left at the end of a round add to the next round's. Anti: weapons used in a round are gone "
             "for the rest of the match."},
    {.rule = SchemeRule::DONOR_CARDS,
     .action = "donor-cards",
     .value = "donor_cards",
     .title = "Donor cards",
     .help = "On: when a team is wiped out, its weapons drop in a crate the others can pick up."},
    {.rule = SchemeRule::FALL_DAMAGE,
     .action = "fall-damage",
     .value = "fall_damage",
     .title = "Fall damage",
     .help = "On: worms lose energy when they fall from a height."},
    {.rule = SchemeRule::ROUND_TIME,
     .action = "round-time",
     .value = "round_time",
     .title = "Round time",
     .help = "How long the match plays before sudden death starts."},
    {.rule = SchemeRule::TURN_TIME,
     .action = "turn-time",
     .value = "turn_time",
     .title = "Turn time",
     .help = "How long each turn lasts."},
    {.rule = SchemeRule::RETREAT_TIME,
     .action = "retreat-time",
     .value = "retreat_time",
     .title = "Retreat time",
     .help = "How long a worm has to get away after it fires."},
    {.rule = SchemeRule::ROPE_RETREAT_TIME,
     .action = "rope-retreat-time",
     .value = "rope_retreat_time",
     .title = "Rope retreat time",
     .help = "How long a worm has to get away after it fires from a ninja rope."},
    {.rule = SchemeRule::HOT_SEAT_DELAY,
     .action = "hot-seat-delay",
     .value = "hot_seat_delay",
     .title = "Hot seat delay",
     .help = "How long the game waits before each turn, so the next player can take the controls."},
    {.rule = SchemeRule::SHOW_ROUND_TIME,
     .action = "show-round-time",
     .value = "show_round_time",
     .title = "Show round time",
     .help = "Whether the round's time shows during the match."},
    {.rule = SchemeRule::WEAPON_CRATES,
     .action = "weapon-crates",
     .value = "weapon_crates",
     .title = "Weapon crates",
     .help = "How likely a crate that drops is a weapon crate, against the other kinds."},
    {.rule = SchemeRule::HEALTH_CRATES,
     .action = "health-crates",
     .value = "health_crates",
     .title = "Health crates",
     .help = "How likely a crate that drops is a health crate, against the other kinds."},
    {.rule = SchemeRule::UTILITY_CRATES,
     .action = "utility-crates",
     .value = "utility_crates",
     .title = "Utility crates",
     .help = "How likely a crate that drops is a utility crate, against the other kinds."},
    {.rule = SchemeRule::HEALTH_CRATE_ENERGY,
     .action = "health-crate-energy",
     .value = "health_crate_energy",
     .title = "Health crate energy",
     .help = "How much energy a health crate gives."},
    {.rule = SchemeRule::SET_NO_CRATE_CHANCE,
     .action = "set-no-crate-chance",
     .value = "set_no_crate_chance",
     .title = "No-crate chance",
     .help = "Automatic: the game decides how often no crate drops. Set: the chance below decides."},
    {.rule = SchemeRule::NO_CRATE_CHANCE,
     .action = "no-crate-chance",
     .value = "no_crate_chance",
     .title = "Chance",
     .help = "How likely it is that no crate drops at the start of a turn."},
    {.rule = SchemeRule::OBJECTS,
     .action = "objects",
     .value = "objects",
     .title = "Objects",
     .help = "What lies on the map as the match starts: mines, oil drums or both."},
    {.rule = SchemeRule::OBJECT_COUNT,
     .action = "object-count",
     .value = "object_count",
     .title = "How many",
     .help = "How many objects lie on the map."},
    {.rule = SchemeRule::DUD_MINES,
     .action = "dud-mines",
     .value = "dud_mines",
     .title = "Dud mines",
     .help = "On: some mines never go off."},
    {.rule = SchemeRule::MINE_FUSE,
     .action = "mine-fuse",
     .value = "mine_fuse",
     .title = "Mine fuse",
     .help = "How long a mine waits before it goes off once a worm comes near."},
    {.rule = SchemeRule::SUDDEN_DEATH,
     .action = "sudden-death",
     .value = "sudden_death",
     .title = "Sudden death",
     .help = "What happens when the round time runs out. The water rises in every way but Round ends."},
    {.rule = SchemeRule::WATER_RISE,
     .action = "water-rise",
     .value = "water_rise",
     .title = "Water rise",
     .help = "How far the water rises each turn in sudden death."},
    {.rule = SchemeRule::AUTOMATIC_REPLAYS,
     .action = "automatic-replays",
     .value = "automatic_replays",
     .title = "Automatic replays",
     .help = "Whether the game shows a turn's best moments again after it."},
}};

struct GroupName {
    RuleGroup group;
    std::string_view key;
    // As the title line's sections name it.
    std::string_view title;
};

constexpr std::array<GroupName, match_setup::RULE_GROUPS.size()> GROUP_NAMES{{
    {.group = RuleGroup::GAME, .key = "game", .title = "GAME"},
    {.group = RuleGroup::TIME, .key = "time", .title = "TIME"},
    {.group = RuleGroup::CRATES, .key = "crates", .title = "CRATES"},
    {.group = RuleGroup::OBJECTS, .key = "objects", .title = "OBJECTS"},
    {.group = RuleGroup::SUDDEN_DEATH, .key = "sudden-death", .title = "SUDDEN DEATH"},
    {.group = RuleGroup::GENERAL, .key = "general", .title = "GENERAL"},
}};

constexpr std::array<std::string_view, 2> OFF_ON{"Off", "On"};
constexpr std::array<std::string_view, 3> WORM_SELECT_NAMES{"Off", "On", "Random"};
constexpr std::array<std::string_view, 2> PLACING_NAMES{"Automatic", "Manual"};
constexpr std::array<std::string_view, 3> STOCKPILING_NAMES{"Off", "On", "Anti"};
constexpr std::array<std::string_view, 2> CHANCE_NAMES{"Automatic", "Set"};
constexpr std::array<std::string_view, 4> OBJECT_NAMES{"None", "Mines", "Oil drums", "Mines and oil drums"};
constexpr std::array<std::string_view, 4> SUDDEN_DEATH_NAMES{"Round ends", "Nuclear test", "Energy drops to 1",
                                                             "Nothing"};
// The water rises 5 * rate * rate pixels a turn in sudden death, the rate
// being the scheme's water rise (sim/src/setup/scheme_expansion.cc).
constexpr std::int32_t WATER_RISE_STEP = 5;
// Wins' pictures.
constexpr std::array<std::int32_t, 7> WINS_SHOWN{0, 1, 2, 3, 5, 7, 9};
// The mine fuse's last picture.
constexpr std::int32_t RANDOM_FUSE = 4;

const RuleName& name_of(SchemeRule rule) { return *std::ranges::find(RULE_NAMES, rule, &RuleName::rule); }

const GroupName& group_of(RuleGroup group) { return *std::ranges::find(GROUP_NAMES, group, &GroupName::group); }

std::optional<match_setup::StepWay> way_named(std::string_view name) {
    if (name == "up") {
        return match_setup::StepWay::UP;
    }

    if (name == "down") {
        return match_setup::StepWay::DOWN;
    }

    return std::nullopt;
}

}  // namespace

std::string rule_text(SchemeRule rule, std::int32_t shown) {
    // The rules shown as pictures count from 0.
    const auto picture = static_cast<std::size_t>(std::max(shown, 0));
    switch (rule) {
    case SchemeRule::TURN_TIME:
        return shown < 0 ? std::string("Infinite") : std::format("{} s", shown);
    case SchemeRule::ROUND_TIME:
        return shown < 0 ? std::format("{} s", -shown) : std::format("{} min", shown);
    case SchemeRule::RETREAT_TIME:
    case SchemeRule::ROPE_RETREAT_TIME:
    case SchemeRule::HOT_SEAT_DELAY:
        return std::format("{} s", shown);
    case SchemeRule::MINE_FUSE:
        return shown == RANDOM_FUSE ? std::string("Random") : std::format("{} s", shown);
    case SchemeRule::WEAPON_CRATES:
    case SchemeRule::HEALTH_CRATES:
    case SchemeRule::UTILITY_CRATES:
    case SchemeRule::NO_CRATE_CHANCE:
        return std::format("{} %", shown);
    case SchemeRule::WINS:
        return std::to_string(WINS_SHOWN.at(picture));
    case SchemeRule::WORM_SELECT:
        return std::string(WORM_SELECT_NAMES.at(picture));
    case SchemeRule::PLACING_WORMS:
        return std::string(PLACING_NAMES.at(picture));
    case SchemeRule::STOCKPILING:
        return std::string(STOCKPILING_NAMES.at(picture));
    case SchemeRule::SET_NO_CRATE_CHANCE:
        return std::string(CHANCE_NAMES.at(picture));
    case SchemeRule::OBJECTS:
        return std::string(OBJECT_NAMES.at(picture));
    case SchemeRule::SUDDEN_DEATH:
        return std::string(SUDDEN_DEATH_NAMES.at(picture));
    case SchemeRule::ARTILLERY_MODE:
    case SchemeRule::DONOR_CARDS:
    case SchemeRule::FALL_DAMAGE:
    case SchemeRule::SHOW_ROUND_TIME:
    case SchemeRule::DUD_MINES:
    case SchemeRule::AUTOMATIC_REPLAYS:
        return std::string(OFF_ON.at(picture));
    case SchemeRule::WATER_RISE:
        return shown == 0 ? std::string("None") : std::format("{} px a turn", WATER_RISE_STEP * shown * shown);
    case SchemeRule::HEALTH_CRATE_ENERGY:
        return std::format("{} energy", shown);
    case SchemeRule::WORM_ENERGY:
    case SchemeRule::OBJECT_COUNT:
        break;
    }

    return std::to_string(shown);
}

std::string_view wormhead_turn_mode_text(assets::WormheadTurnMode mode) {
    return mode == assets::WormheadTurnMode::SIMULTANEOUS ? "Simultaneous" : "Sequential";
}

rmlui::PageValues scheme_rules_values(const game::MatchScheme& scheme, RulesSection section, bool over_lobby,
                                      bool show_wormhead) {
    const std::string_view group_key =
        std::holds_alternative<RuleGroup>(section) ? group_of(std::get<RuleGroup>(section)).key : WORMHEAD_KEY;
    const std::string turn_mode =
        show_wormhead ? std::string(wormhead_turn_mode_text(scheme.wormhead_rules().turn_mode)) : std::string();
    rmlui::PageValues values{
        {"group", std::string(group_key)},
        {"scheme_name", scheme.name()},
        {"back_hint", std::string(over_lobby ? "Back to the lobby" : "Back to Match setup")},
        {"wormhead_turn_mode", turn_mode},
    };
    rmlui::PageRows cards;
    for (const RuleName& name : RULE_NAMES) {
        std::string text = rule_text(name.rule, match_setup::shown_scheme_rule(scheme.bytes(), name.rule));
        cards.push_back({{"key", std::string(name.action)},
                         {"group", std::format("{} OPTIONS", group_of(match_setup::rule_group(name.rule)).title)},
                         {"title", std::string(name.title)},
                         {"help", std::string(name.help)},
                         {"value", text}});
        values.emplace(std::string(name.value), std::move(text));
        values.emplace(std::format("{}_shown", name.value), match_setup::scheme_rule_shown(scheme.bytes(), name.rule));
    }

    if (show_wormhead) {
        cards.push_back({{"key", std::string(WORMHEAD_TURN_MODE_KEY)},
                         {"group", "WORMHEAD RULES"},
                         {"title", "Turn mode"},
                         {"help", std::string(WORMHEAD_TURN_MODE_HELP)},
                         {"value", turn_mode}});
    }

    values.emplace("cards", std::move(cards));
    return values;
}

SchemeTab scheme_tab_of(RulesSection section) {
    if (const auto* group = std::get_if<RuleGroup>(&section)) {
        return *group;
    }

    return WORMHEAD_TAB;
}

rmlui::PageValues scheme_tab_sections(SchemeTab shown, bool show_wormhead) {
    rmlui::PageRows rows;
    for (const GroupName& named : GROUP_NAMES) {
        rows.push_back({{"title", std::string(named.title)},
                        {"action", std::format("{}{}", GROUP_ACTION, named.key)},
                        {"shown", shown == SchemeTab(named.group)}});
    }

    rows.push_back({{"title", std::string(WEAPONS_TITLE)},
                    {"action", std::string(menu::OPEN_SCHEME_WEAPONS)},
                    {"shown", shown == WEAPONS_TAB}});
    if (show_wormhead) {
        rows.push_back({{"title", std::string(WORMHEAD_TITLE)},
                        {"action", std::format("{}{}", GROUP_ACTION, WORMHEAD_KEY)},
                        {"shown", shown == WORMHEAD_TAB}});
    }

    return {{"sections", std::move(rows)}, {"has_sections", true}};
}

std::expected<void, std::string> add_scheme_rules_model(rmlui::UI& ui) {
    rmlui::PageValues values = scheme_rules_values(game::MatchScheme(), RuleGroup::GAME);
    values.emplace("about", std::string());
    return ui.add_model(SCHEME_RULES_MODEL, values);
}

void show_scheme_rules(rmlui::UI& ui, const game::MatchScheme& scheme, RulesSection section, bool over_lobby,
                       bool show_wormhead) {
    for (const auto& [name, value] : scheme_rules_values(scheme, section, over_lobby, show_wormhead)) {
        if (const auto set = ui.set_value(SCHEME_RULES_MODEL, name, value); !set) {
            spdlog::error("the scheme's rules can't show {}: {}", name, set.error());
        }
    }
}

void show_scheme_tabs(rmlui::UI& ui, SchemeTab shown, bool show_wormhead) {
    for (const auto& [name, value] : scheme_tab_sections(shown, show_wormhead)) {
        if (const auto set = ui.set_value(SECTIONS_MODEL, name, value); !set) {
            spdlog::error("the title line can't show the scheme's {}: {}", name, set.error());
        }
    }
}

std::string first_rule_id(RulesSection section) {
    const auto* group = std::get_if<RuleGroup>(&section);
    if (group == nullptr) {
        return std::string(WORMHEAD_TURN_MODE_KEY);
    }

    const auto first = std::ranges::find(match_setup::SCHEME_RULES, *group, match_setup::rule_group);
    return std::format("{}{}", RULE_ID, name_of(*first).action);
}

std::optional<RuleStep> rule_step(std::string_view action) {
    if (!action.starts_with(RULE_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(RULE_ACTION.size());
    const std::size_t colon = named.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }

    const auto way = way_named(named.substr(colon + 1));
    const auto rule = std::ranges::find(RULE_NAMES, named.substr(0, colon), &RuleName::action);
    if (!way || rule == RULE_NAMES.end()) {
        return std::nullopt;
    }

    return RuleStep{.rule = rule->rule, .way = *way};
}

std::optional<WormheadRuleStep> wormhead_rule_step(std::string_view action) {
    if (!action.starts_with(WORMHEAD_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(WORMHEAD_ACTION.size());
    const std::size_t colon = named.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }

    const auto way = way_named(named.substr(colon + 1));
    if (!way || named.substr(0, colon) != WORMHEAD_TURN_MODE_ACTION) {
        return std::nullopt;
    }

    return WormheadRuleStep{.rule = WormheadRule::TURN_MODE, .way = *way};
}

void step_wormhead_rule(game::MatchScheme& scheme, WormheadRule rule, match_setup::StepWay /*way*/) {
    assets::WormheadRules rules = scheme.wormhead_rules();
    switch (rule) {
    case WormheadRule::TURN_MODE:
        rules.turn_mode = rules.turn_mode == assets::WormheadTurnMode::SEQUENTIAL
                              ? assets::WormheadTurnMode::SIMULTANEOUS
                              : assets::WormheadTurnMode::SEQUENTIAL;
        break;
    }

    scheme.set_wormhead_rules(rules);
}

std::optional<RuleGroup> rules_group_chosen(std::string_view action) {
    if (!action.starts_with(GROUP_ACTION)) {
        return std::nullopt;
    }

    const auto group = std::ranges::find(GROUP_NAMES, action.substr(GROUP_ACTION.size()), &GroupName::key);
    if (group == GROUP_NAMES.end()) {
        return std::nullopt;
    }

    return group->group;
}

std::optional<RulesSection> rules_section_chosen(std::string_view action) {
    if (const auto group = rules_group_chosen(action)) {
        return *group;
    }

    if (action.starts_with(GROUP_ACTION) && action.substr(GROUP_ACTION.size()) == WORMHEAD_KEY) {
        return WORMHEAD_SECTION;
    }

    return std::nullopt;
}

}  // namespace wh::app
