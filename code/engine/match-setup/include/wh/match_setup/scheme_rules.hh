// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::step_scheme_rule -- the game options window's controls, in
// its six groups, and how a press steps each one's scheme byte as WA.exe
// 3.8.1's controls do (the library's src/control_steps.hh says how the two
// kinds step, and what of it isn't traced in WA.exe yet).
//
// Most are a number control with presets or a picture control whose
// picture is the byte. The others:
// - the three crate chances store 0, 10 ... 100 and show the picture of
//   byte / 10;
// - the no-crate chance (extended option 0x14) is a switch and a chance:
//   the switch off stores 0xFF, automatic, and turning it on stores 0
//  ; the chance then steps 0, 10 ... 100;
// - hazardous objects (0x11) is one control for the kind of objects (none,
//   mines, oil drums, both) and how many: an index n from 1 to 59 shows n
//   below 30, 5n - 120 up to 43 and 10n - 340 after, and the byte is
//   {0, 1, 2, 5}[kind] for 8 objects, else kind | 4 * (n + 2);
// - the mine fuse stores 0 to 4, 4 random, and shows a byte outside
//   {0, 1, 2, 4} as 3;
// - dud mines and the mine fuse show only with mines, the water rise only
//   with sudden death, and the chance only with the switch on.
//
// Not traced in WA.exe, and WORMHEAD's own readings until they are:
// - a hazardous objects byte that isn't one the control writes reads as 8
//   objects of the kind in its low two bits;
// - how many objects shows only with a kind of objects;
// - a crate chance byte of 110 or more, past the last picture, shows as
//   100 %.
//
// WA also steps a number control, and the objects' count, by 1 with Shift.
// WORMHEAD offers only the presets, and steps the count by its index.
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::match_setup {

// The window's groups, in its order.
enum class RuleGroup : std::uint8_t {
    GAME,
    TIME,
    CRATES,
    OBJECTS,
    SUDDEN_DEATH,
    GENERAL,
};

inline constexpr std::array RULE_GROUPS{RuleGroup::GAME,    RuleGroup::TIME,         RuleGroup::CRATES,
                                        RuleGroup::OBJECTS, RuleGroup::SUDDEN_DEATH, RuleGroup::GENERAL};

// Group by group: rule_group goes by this order.
enum class SchemeRule : std::uint8_t {
    // Game
    WORM_ENERGY,
    WINS,
    WORM_SELECT,
    PLACING_WORMS,
    ARTILLERY_MODE,
    STOCKPILING,
    DONOR_CARDS,
    FALL_DAMAGE,
    // Time
    ROUND_TIME,
    TURN_TIME,
    RETREAT_TIME,
    ROPE_RETREAT_TIME,
    HOT_SEAT_DELAY,
    SHOW_ROUND_TIME,
    // Crates
    WEAPON_CRATES,
    HEALTH_CRATES,
    UTILITY_CRATES,
    HEALTH_CRATE_ENERGY,
    // The no-crate chance's switch: 0 automatic, 1 a set chance.
    SET_NO_CRATE_CHANCE,
    NO_CRATE_CHANCE,
    // Objects
    OBJECTS,
    OBJECT_COUNT,
    DUD_MINES,
    MINE_FUSE,
    // Sudden death
    SUDDEN_DEATH,
    WATER_RISE,
    // General
    AUTOMATIC_REPLAYS,
};

// In the window's order, group by group.
inline constexpr std::array SCHEME_RULES{
    SchemeRule::WORM_ENERGY,
    SchemeRule::WINS,
    SchemeRule::WORM_SELECT,
    SchemeRule::PLACING_WORMS,
    SchemeRule::ARTILLERY_MODE,
    SchemeRule::STOCKPILING,
    SchemeRule::DONOR_CARDS,
    SchemeRule::FALL_DAMAGE,
    SchemeRule::ROUND_TIME,
    SchemeRule::TURN_TIME,
    SchemeRule::RETREAT_TIME,
    SchemeRule::ROPE_RETREAT_TIME,
    SchemeRule::HOT_SEAT_DELAY,
    SchemeRule::SHOW_ROUND_TIME,
    SchemeRule::WEAPON_CRATES,
    SchemeRule::HEALTH_CRATES,
    SchemeRule::UTILITY_CRATES,
    SchemeRule::HEALTH_CRATE_ENERGY,
    SchemeRule::SET_NO_CRATE_CHANCE,
    SchemeRule::NO_CRATE_CHANCE,
    SchemeRule::OBJECTS,
    SchemeRule::OBJECT_COUNT,
    SchemeRule::DUD_MINES,
    SchemeRule::MINE_FUSE,
    SchemeRule::SUDDEN_DEATH,
    SchemeRule::WATER_RISE,
    SchemeRule::AUTOMATIC_REPLAYS,
};

// The scheme body a rule is read from and written to.
using SchemeBytes = std::span<std::uint8_t, assets::SCHEME_BODY_SIZE>;
using ConstSchemeBytes = std::span<const std::uint8_t, assets::SCHEME_BODY_SIZE>;

[[nodiscard]] RuleGroup rule_group(SchemeRule rule);

// The body offset of the byte the rule reads and writes.
[[nodiscard]] std::size_t rule_offset(SchemeRule rule);

// The body after a step `way` of the rule.
void step_scheme_rule(SchemeBytes body, SchemeRule rule, StepWay way, StepEnds ends);

// The value the rule's control shows: the number itself for a number
// control, signed for the times; the crate chances in percent; how many
// objects; and for the others the index of the picture shown (the mine
// fuse's 4 is random; the switch 0 automatic, 1 set). For a rule whose
// control doesn't show (scheme_rule_shown) the value means nothing.
[[nodiscard]] std::int32_t shown_scheme_rule(ConstSchemeBytes body, SchemeRule rule);

// Whether the window shows the rule's control for the body.
[[nodiscard]] bool scheme_rule_shown(ConstSchemeBytes body, SchemeRule rule);

}  // namespace wh::match_setup
