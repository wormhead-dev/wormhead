// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_rules_page.hh>

#include <pages/sections_page.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/wormhead_rules.hh>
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
#include <ranges>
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
// Turn mode's row, which a match plays, so one that always shows.
constexpr std::string_view WORMHEAD_FIRST_ID = "wormhead-turn-mode";
constexpr std::string_view RULE_ID = "rule-";

struct WormheadRuleName {
    WormheadRule rule;
    std::string_view action;
    std::string_view value;
    std::string_view title;
    std::string_view help;
};

constexpr std::array<WormheadRuleName, 15> WORMHEAD_RULE_NAMES{{
    {.rule = WormheadRule::TURN_MODE,
     .action = "turn-mode",
     .value = "wormhead_turn_mode",
     .title = "Turn mode",
     .help = "Sequential: teams take turns one at a time. Simultaneous: every team plays in the same turn window "
             "(online WORMHEAD lobbies only)."},
    {.rule = WormheadRule::TURN_END,
     .action = "turn-end",
     .value = "wormhead_turn_end",
     .title = "Turn end",
     .help = "Settle: the next turn waits for physics to finish. Immediate: the next turn starts right away while "
             "physics continues."},
    {.rule = WormheadRule::GAME_MODE,
     .action = "game-mode",
     .value = "wormhead_game_mode",
     .title = "Game mode",
     .help = "Standard: last team or alliance standing wins. Race: reach the finish zone first (not playable yet)."},
    {.rule = WormheadRule::GHOST_WORMS,
     .action = "ghost-worms",
     .value = "wormhead_ghost_worms",
     .title = "Ghost worms",
     .help = "On: worms pass through other worms instead of colliding (not playable yet)."},
    {.rule = WormheadRule::CRATE_BEFORE_ATTACK,
     .action = "crate-before-attack",
     .value = "wormhead_crate_before_attack",
     .title = "Crate before attack",
     .help = "Requires picking up a matching crate before attacking. Weapon includes utility crates and donor cards "
             "(not playable yet)."},
    {.rule = WormheadRule::ATTACK_FROM_ROPE,
     .action = "attack-from-rope",
     .value = "wormhead_attack_from_rope",
     .title = "Attack from rope",
     .help = "On: attacks must be fired from the ninja rope (not playable yet)."},
    {.rule = WormheadRule::ATTACK_TARGET,
     .action = "attack-target",
     .value = "wormhead_attack_target",
     .title = "Attack target",
     .help = "Restricts which enemy team may be hurt: Leader (KTL) or Not last (ABL) (not playable yet)."},
    {.rule = WormheadRule::FOG_OF_WAR,
     .action = "fog-of-war",
     .value = "wormhead_fog_of_war",
     .title = "Fog of war",
     .help = "On: hides parts of the map beyond each worm's sight (not playable yet)."},
    {.rule = WormheadRule::FOG_RADIUS,
     .action = "fog-radius",
     .value = "wormhead_fog_radius",
     .title = "Fog radius",
     .help = "How far each worm sees through fog of war, in pixels."},
    {.rule = WormheadRule::FOG_CELL_SIZE,
     .action = "fog-cell-size",
     .value = "wormhead_fog_cell_size",
     .title = "Fog cell size",
     .help = "Size of each fog of war visibility cell, in pixels."},
    {.rule = WormheadRule::FOG_LINE_OF_SIGHT,
     .action = "fog-line-of-sight",
     .value = "wormhead_fog_line_of_sight",
     .title = "Fog line of sight",
     .help = "On: land blocks a worm's sight through fog of war."},
    {.rule = WormheadRule::RISING_WATER,
     .action = "rising-water",
     .value = "wormhead_rising_water",
     .title = "Rising water",
     .help = "On: the water rises between turns on the schedule below. Sudden death's own rise comes on top."},
    {.rule = WormheadRule::WATER_FIRST_TURN,
     .action = "water-first-turn",
     .value = "wormhead_water_first_turn",
     .title = "Water first turn",
     .help = "Completed turns before the water rises for the first time. Simultaneous turns count as one."},
    {.rule = WormheadRule::WATER_INTERVAL,
     .action = "water-interval",
     .value = "wormhead_water_interval",
     .title = "Water interval",
     .help = "How many turns pass between each water rise."},
    {.rule = WormheadRule::WATER_RISE,
     .action = "water-rise",
     .value = "wormhead_water_rise",
     .title = "Water rise",
     .help = "How many pixels the water rises each time."},
}};

constexpr std::array<std::string_view, 2> GAME_MODE_NAMES{"Standard", "Race"};
constexpr std::array<std::string_view, 2> TURN_END_NAMES{"Immediate", "Settle"};
constexpr std::array<std::string_view, 4> CRATE_BEFORE_ATTACK_NAMES{"Off", "Any", "Weapon", "Health"};
constexpr std::array<std::string_view, 3> ATTACK_TARGET_NAMES{"Off", "Leader (KTL)", "Not last (ABL)"};
constexpr std::array<std::int32_t, 8> FOG_RADIUS_STEPS{240, 320, 480, 640, 800, 960, 1280, 1600};
constexpr std::array<std::int32_t, 4> FOG_CELL_SIZE_STEPS{4, 8, 16, 32};
constexpr std::array<std::int32_t, 10> WATER_FIRST_TURN_STEPS{0, 1, 2, 4, 8, 12, 16, 20, 25, 30};
constexpr std::array<std::int32_t, 7> WATER_INTERVAL_STEPS{1, 2, 3, 4, 5, 8, 10};
constexpr std::array<std::int32_t, 9> WATER_RISE_STEPS{5, 10, 15, 20, 30, 40, 50, 75, 100};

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

template <typename Enum, std::size_t COUNT>
Enum step_enum_round(Enum current, match_setup::StepWay way) {
    const auto index = std::min(static_cast<std::size_t>(std::to_underlying(current)), COUNT - 1);
    const std::size_t next = way == match_setup::StepWay::UP ? (index + 1) % COUNT : (index + COUNT - 1) % COUNT;
    return static_cast<Enum>(next);
}

template <std::size_t COUNT>
std::int32_t step_preset_round(std::int32_t current, const std::array<std::int32_t, COUNT>& steps,
                               match_setup::StepWay way) {
    if (way == match_setup::StepWay::UP) {
        const auto next = std::ranges::find_if(steps, [current](std::int32_t value) { return value > current; });
        return next == steps.end() ? steps.front() : *next;
    }

    const auto prev = std::ranges::find_if(std::ranges::reverse_view(steps),
                                           [current](std::int32_t value) { return value < current; });
    return prev == steps.rend() ? steps.back() : *prev;
}

std::string turns_text(std::int32_t turns) { return std::format("{} {}", turns, turns == 1 ? "turn" : "turns"); }

std::string wormhead_rule_text(const assets::WormheadRules& rules, WormheadRule rule) {
    const assets::WormheadFogOfWarRule fog = rules.fog_of_war.value_or(assets::WormheadFogOfWarRule{});
    const assets::WormheadRisingWaterRule water = rules.rising_water.value_or(assets::WormheadRisingWaterRule{});
    switch (rule) {
    case WormheadRule::GAME_MODE:
        return std::string(GAME_MODE_NAMES.at(std::to_underlying(rules.game_mode)));
    case WormheadRule::TURN_MODE:
        return std::string(wormhead_turn_mode_text(rules.turn_mode));
    case WormheadRule::TURN_END:
        return std::string(TURN_END_NAMES.at(std::to_underlying(rules.turn_end)));
    case WormheadRule::GHOST_WORMS:
        return std::string(OFF_ON.at(rules.ghost_worms ? 1 : 0));
    case WormheadRule::CRATE_BEFORE_ATTACK:
        return std::string(CRATE_BEFORE_ATTACK_NAMES.at(std::to_underlying(rules.community.crate_before_attack)));
    case WormheadRule::ATTACK_FROM_ROPE:
        return std::string(OFF_ON.at(rules.community.require_attack_from_rope ? 1 : 0));
    case WormheadRule::ATTACK_TARGET:
        return std::string(ATTACK_TARGET_NAMES.at(std::to_underlying(rules.community.attack_target)));
    case WormheadRule::FOG_OF_WAR:
        return std::string(OFF_ON.at(rules.fog_of_war.has_value() ? 1 : 0));
    case WormheadRule::FOG_RADIUS:
        return std::format("{} px", fog.radius);
    case WormheadRule::FOG_CELL_SIZE:
        return std::format("{} px", fog.cell_size);
    case WormheadRule::FOG_LINE_OF_SIGHT:
        return std::string(OFF_ON.at(fog.line_of_sight ? 1 : 0));
    case WormheadRule::RISING_WATER:
        return std::string(OFF_ON.at(rules.rising_water.has_value() ? 1 : 0));
    case WormheadRule::WATER_FIRST_TURN:
        return turns_text(water.first_turn);
    case WormheadRule::WATER_INTERVAL:
        return turns_text(water.interval);
    case WormheadRule::WATER_RISE:
        break;
    }

    return std::format("{} px", water.rise_pixels);
}

// `rules` with one step of a rule, going round at the ends. A setting of fog
// of war or rising water steps only while its switch is on.
assets::WormheadRules stepped_wormhead_rules(assets::WormheadRules rules, WormheadRule rule, match_setup::StepWay way) {
    switch (rule) {
    case WormheadRule::GAME_MODE:
        rules.game_mode = step_enum_round<assets::WormheadGameMode, GAME_MODE_NAMES.size()>(rules.game_mode, way);
        break;
    case WormheadRule::TURN_MODE:
        rules.turn_mode = step_enum_round<assets::WormheadTurnMode, 2>(rules.turn_mode, way);
        break;
    case WormheadRule::TURN_END:
        rules.turn_end = step_enum_round<assets::WormheadTurnEndPolicy, TURN_END_NAMES.size()>(rules.turn_end, way);
        break;
    case WormheadRule::GHOST_WORMS:
        rules.ghost_worms = !rules.ghost_worms;
        break;
    case WormheadRule::CRATE_BEFORE_ATTACK:
        rules.community.crate_before_attack =
            step_enum_round<assets::WormheadCrateBeforeAttack, CRATE_BEFORE_ATTACK_NAMES.size()>(
                rules.community.crate_before_attack, way);
        break;
    case WormheadRule::ATTACK_FROM_ROPE:
        rules.community.require_attack_from_rope = !rules.community.require_attack_from_rope;
        break;
    case WormheadRule::ATTACK_TARGET:
        rules.community.attack_target = step_enum_round<assets::WormheadAttackTargetRule, ATTACK_TARGET_NAMES.size()>(
            rules.community.attack_target, way);
        break;
    case WormheadRule::FOG_OF_WAR:
        rules.fog_of_war = rules.fog_of_war ? std::nullopt : std::optional(assets::WormheadFogOfWarRule{});
        break;
    case WormheadRule::FOG_RADIUS:
        if (!rules.fog_of_war) {
            return rules;
        }

        rules.fog_of_war->radius = step_preset_round(rules.fog_of_war->radius, FOG_RADIUS_STEPS, way);
        break;
    case WormheadRule::FOG_CELL_SIZE:
        if (!rules.fog_of_war) {
            return rules;
        }

        rules.fog_of_war->cell_size = step_preset_round(rules.fog_of_war->cell_size, FOG_CELL_SIZE_STEPS, way);
        break;
    case WormheadRule::FOG_LINE_OF_SIGHT:
        if (!rules.fog_of_war) {
            return rules;
        }

        rules.fog_of_war->line_of_sight = !rules.fog_of_war->line_of_sight;
        break;
    case WormheadRule::RISING_WATER:
        rules.rising_water = rules.rising_water ? std::nullopt : std::optional(assets::WormheadRisingWaterRule{});
        break;
    case WormheadRule::WATER_FIRST_TURN:
        if (!rules.rising_water) {
            return rules;
        }

        rules.rising_water->first_turn = step_preset_round(rules.rising_water->first_turn, WATER_FIRST_TURN_STEPS, way);
        break;
    case WormheadRule::WATER_INTERVAL:
        if (!rules.rising_water) {
            return rules;
        }

        rules.rising_water->interval = step_preset_round(rules.rising_water->interval, WATER_INTERVAL_STEPS, way);
        break;
    case WormheadRule::WATER_RISE:
        if (!rules.rising_water) {
            return rules;
        }

        rules.rising_water->rise_pixels = step_preset_round(rules.rising_water->rise_pixels, WATER_RISE_STEPS, way);
        break;
    }

    return rules;
}

// Whether a match plays the rule at a value other than its default: what
// one step from a scheme without WORMHEAD rules gives is asked of the match
// set-up's own check, so a rule's row comes by itself once a match plays it.
// A setting of fog of war or rising water steps nothing there, and follows
// its switch instead.
bool plays_wormhead_rule(WormheadRule rule) {
    const assets::WormheadRules stepped = stepped_wormhead_rules({}, rule, match_setup::StepWay::UP);
    return stepped != assets::WormheadRules{} &&
           !match_setup::playable_wormhead_rules(match_setup::wormhead_rules_of(stepped)).has_value();
}

// Whether the scheme has the rule at a value other than its default; for a
// setting of fog of war or rising water, whether its switch is on.
bool wormhead_rule_set(const assets::WormheadRules& rules, WormheadRule rule) {
    const assets::WormheadRules plain{};
    switch (rule) {
    case WormheadRule::GAME_MODE:
        return rules.game_mode != plain.game_mode;
    case WormheadRule::TURN_MODE:
        return rules.turn_mode != plain.turn_mode;
    case WormheadRule::TURN_END:
        return rules.turn_end != plain.turn_end;
    case WormheadRule::GHOST_WORMS:
        return rules.ghost_worms != plain.ghost_worms;
    case WormheadRule::CRATE_BEFORE_ATTACK:
        return rules.community.crate_before_attack != plain.community.crate_before_attack;
    case WormheadRule::ATTACK_FROM_ROPE:
        return rules.community.require_attack_from_rope != plain.community.require_attack_from_rope;
    case WormheadRule::ATTACK_TARGET:
        return rules.community.attack_target != plain.community.attack_target;
    case WormheadRule::FOG_OF_WAR:
    case WormheadRule::FOG_RADIUS:
    case WormheadRule::FOG_CELL_SIZE:
    case WormheadRule::FOG_LINE_OF_SIGHT:
        return rules.fog_of_war.has_value();
    case WormheadRule::RISING_WATER:
    case WormheadRule::WATER_FIRST_TURN:
    case WormheadRule::WATER_INTERVAL:
    case WormheadRule::WATER_RISE:
        break;
    }

    return rules.rising_water.has_value();
}

}  // namespace

bool wormhead_rule_shown(const assets::WormheadRules& rules, WormheadRule rule) {
    return plays_wormhead_rule(rule) || wormhead_rule_set(rules, rule);
}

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
    rmlui::PageValues values{
        {"group", std::string(group_key)},
        {"scheme_name", scheme.name()},
        {"back_hint", std::string(over_lobby ? "Back to the lobby" : "Back to Match setup")},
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

    const assets::WormheadRules& wormhead = scheme.wormhead_rules();
    for (const WormheadRuleName& name : WORMHEAD_RULE_NAMES) {
        const bool shown = show_wormhead && wormhead_rule_shown(wormhead, name.rule);
        std::string text = show_wormhead ? wormhead_rule_text(wormhead, name.rule) : std::string();
        if (shown) {
            cards.push_back({{"key", std::format("wormhead-{}", name.action)},
                             {"group", "WORMHEAD RULES"},
                             {"title", std::string(name.title)},
                             {"help", std::string(name.help)},
                             {"value", text}});
        }

        values.emplace(std::string(name.value), std::move(text));
        values.emplace(std::format("{}_shown", name.value), shown);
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
    const std::string_view active_key =
        std::holds_alternative<RuleGroup>(section) ? group_of(std::get<RuleGroup>(section)).key : WORMHEAD_KEY;
    for (const GroupName& named : GROUP_NAMES) {
        ui.set_page_class(std::format("rules-{}", named.key), named.key == active_key);
    }

    ui.set_page_class(std::format("rules-{}", WORMHEAD_KEY), active_key == WORMHEAD_KEY);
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
        return std::string(WORMHEAD_FIRST_ID);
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
    const auto rule = std::ranges::find(WORMHEAD_RULE_NAMES, named.substr(0, colon), &WormheadRuleName::action);
    if (!way || rule == WORMHEAD_RULE_NAMES.end()) {
        return std::nullopt;
    }

    return WormheadRuleStep{.rule = rule->rule, .way = *way};
}

void step_wormhead_rule(game::MatchScheme& scheme, WormheadRule rule, match_setup::StepWay way) {
    scheme.set_wormhead_rules(stepped_wormhead_rules(scheme.wormhead_rules(), rule, way));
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
