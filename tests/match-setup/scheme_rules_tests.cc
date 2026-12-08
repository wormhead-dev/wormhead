// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

using wh::match_setup::rule_group;
using wh::match_setup::RULE_GROUPS;
using wh::match_setup::rule_offset;
using wh::match_setup::RuleGroup;
using wh::match_setup::scheme_rule_shown;
using wh::match_setup::SCHEME_RULES;
using wh::match_setup::SchemeRule;
using wh::match_setup::shown_scheme_rule;
using wh::match_setup::step_scheme_rule;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;

namespace {

using Body = std::array<std::uint8_t, wh::assets::SCHEME_BODY_SIZE>;

// The no-crate chance's byte, extended option 0x14.
constexpr std::size_t NO_CRATE_CHANCE = 0x138;

// A body with the rule's byte set to `byte`.
Body with(SchemeRule rule, std::uint8_t byte) {
    Body body{};
    body.at(rule_offset(rule)) = byte;
    return body;
}

// The rule's byte after steps `way`, one each, from `byte`.
std::vector<std::uint8_t> steps(SchemeRule rule, std::uint8_t byte, StepWay way, std::size_t count,
                                StepEnds ends = StepEnds::WRAP) {
    Body body = with(rule, byte);
    std::vector<std::uint8_t> each;
    for (std::size_t step = 0; step < count; ++step) {
        step_scheme_rule(body, rule, way, ends);
        each.push_back(body.at(rule_offset(rule)));
    }

    return each;
}

std::int32_t shown(SchemeRule rule, std::uint8_t byte) { return shown_scheme_rule(with(rule, byte), rule); }

std::vector<std::uint8_t> bytes(std::initializer_list<int> values) {
    std::vector<std::uint8_t> each;
    for (const int value : values) {
        each.push_back(static_cast<std::uint8_t>(value));
    }

    return each;
}

}  // namespace

TEST_CASE("each rule is a control of its group, and sets its scheme byte", "[scheme-rules]") {
    const auto [rule, offset, group] = GENERATE(std::tuple(SchemeRule::WORM_ENERGY, 0x15U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::WINS, 0x18U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::WORM_SELECT, 0x09U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::PLACING_WORMS, 0x14U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::ARTILLERY_MODE, 0x06U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::STOCKPILING, 0x08U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::DONOR_CARDS, 0x0DU, RuleGroup::GAME),
                                                std::tuple(SchemeRule::FALL_DAMAGE, 0x05U, RuleGroup::GAME),
                                                std::tuple(SchemeRule::ROUND_TIME, 0x17U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::TURN_TIME, 0x16U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::RETREAT_TIME, 0x01U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::ROPE_RETREAT_TIME, 0x02U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::HOT_SEAT_DELAY, 0x00U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::SHOW_ROUND_TIME, 0x03U, RuleGroup::TIME),
                                                std::tuple(SchemeRule::WEAPON_CRATES, 0x0CU, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::HEALTH_CRATES, 0x0EU, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::UTILITY_CRATES, 0x10U, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::HEALTH_CRATE_ENERGY, 0x0FU, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::SET_NO_CRATE_CHANCE, 0x138U, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::NO_CRATE_CHANCE, 0x138U, RuleGroup::CRATES),
                                                std::tuple(SchemeRule::OBJECTS, 0x11U, RuleGroup::OBJECTS),
                                                std::tuple(SchemeRule::OBJECT_COUNT, 0x11U, RuleGroup::OBJECTS),
                                                std::tuple(SchemeRule::DUD_MINES, 0x13U, RuleGroup::OBJECTS),
                                                std::tuple(SchemeRule::MINE_FUSE, 0x12U, RuleGroup::OBJECTS),
                                                std::tuple(SchemeRule::SUDDEN_DEATH, 0x0AU, RuleGroup::SUDDEN_DEATH),
                                                std::tuple(SchemeRule::WATER_RISE, 0x0BU, RuleGroup::SUDDEN_DEATH),
                                                std::tuple(SchemeRule::AUTOMATIC_REPLAYS, 0x04U, RuleGroup::GENERAL));
    CAPTURE(rule);
    CHECK(rule_offset(rule) == offset);
    CHECK(rule_group(rule) == group);
}

TEST_CASE("the rules are listed once each, group by group, in the window's order", "[scheme-rules]") {
    CHECK(std::vector<SchemeRule>(SCHEME_RULES.begin(), SCHEME_RULES.end()) ==
          std::vector<SchemeRule>{SchemeRule::WORM_ENERGY,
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
                                  SchemeRule::AUTOMATIC_REPLAYS});
    CHECK(std::set<SchemeRule>(SCHEME_RULES.begin(), SCHEME_RULES.end()).size() == SCHEME_RULES.size());
    std::size_t group = 0;
    for (const SchemeRule rule : SCHEME_RULES) {
        while (group < RULE_GROUPS.size() && rule_group(rule) != RULE_GROUPS.at(group)) {
            ++group;
        }

        CAPTURE(rule);
        CHECK(group < RULE_GROUPS.size());
    }
}

TEST_CASE("a built-in shows the values its bytes hold", "[scheme-rules]") {
    const wh::assets::SchemeBody builtin = wh::assets::test::made_builtin_schemes().load(2);
    const auto [rule, value] = GENERATE(
        std::pair(SchemeRule::WORM_ENERGY, 100), std::pair(SchemeRule::WINS, 2), std::pair(SchemeRule::WORM_SELECT, 1),
        std::pair(SchemeRule::PLACING_WORMS, 0), std::pair(SchemeRule::ARTILLERY_MODE, 0),
        std::pair(SchemeRule::STOCKPILING, 0), std::pair(SchemeRule::DONOR_CARDS, 0),
        std::pair(SchemeRule::FALL_DAMAGE, 1), std::pair(SchemeRule::ROUND_TIME, 20),
        std::pair(SchemeRule::TURN_TIME, 45), std::pair(SchemeRule::RETREAT_TIME, 3),
        std::pair(SchemeRule::ROPE_RETREAT_TIME, 3), std::pair(SchemeRule::HOT_SEAT_DELAY, 2),
        std::pair(SchemeRule::SHOW_ROUND_TIME, 1), std::pair(SchemeRule::WEAPON_CRATES, 40),
        std::pair(SchemeRule::HEALTH_CRATES, 20), std::pair(SchemeRule::UTILITY_CRATES, 10),
        std::pair(SchemeRule::HEALTH_CRATE_ENERGY, 25), std::pair(SchemeRule::SET_NO_CRATE_CHANCE, 0),
        std::pair(SchemeRule::OBJECTS, 3), std::pair(SchemeRule::OBJECT_COUNT, 8), std::pair(SchemeRule::DUD_MINES, 1),
        std::pair(SchemeRule::MINE_FUSE, 4), std::pair(SchemeRule::SUDDEN_DEATH, 2),
        std::pair(SchemeRule::WATER_RISE, 2), std::pair(SchemeRule::AUTOMATIC_REPLAYS, 1));
    CAPTURE(rule);
    CHECK(shown_scheme_rule(builtin.bytes, rule) == value);
    CHECK(scheme_rule_shown(builtin.bytes, rule));
    CHECK_FALSE(scheme_rule_shown(builtin.bytes, SchemeRule::NO_CRATE_CHANCE));
}

TEST_CASE("a number control goes from preset to preset, round or to its end", "[scheme-rules]") {
    CHECK(steps(SchemeRule::RETREAT_TIME, 0, StepWay::UP, 5) == bytes({3, 5, 10, 0, 3}));
    CHECK(steps(SchemeRule::ROPE_RETREAT_TIME, 4, StepWay::DOWN, 3) == bytes({3, 0, 10}));
    CHECK(steps(SchemeRule::HOT_SEAT_DELAY, 5, StepWay::UP, 3, StepEnds::STOP) == bytes({10, 15, 15}));
    CHECK(steps(SchemeRule::HEALTH_CRATE_ENERGY, 0, StepWay::UP, 2) == bytes({25, 50}));
    CHECK(steps(SchemeRule::HEALTH_CRATE_ENERGY, 250, StepWay::UP, 1) == bytes({25}));
    CHECK(steps(SchemeRule::WORM_ENERGY, 15, StepWay::DOWN, 2, StepEnds::STOP) == bytes({15, 15}));
    // The times are signed: -1 is an infinite turn, below 0 a round in seconds.
    CHECK(steps(SchemeRule::TURN_TIME, 120, StepWay::UP, 2) == bytes({0xFF, 15}));
    CHECK(shown(SchemeRule::TURN_TIME, 0xFF) == -1);
    CHECK(steps(SchemeRule::ROUND_TIME, 0, StepWay::DOWN, 1) == bytes({0xE2}));
    CHECK(shown(SchemeRule::ROUND_TIME, 0xE2) == -30);
}

TEST_CASE("a picture control goes picture by picture, round or to its end", "[scheme-rules]") {
    CHECK(steps(SchemeRule::STOCKPILING, 0, StepWay::UP, 3) == bytes({1, 2, 0}));
    CHECK(steps(SchemeRule::SUDDEN_DEATH, 0, StepWay::DOWN, 2) == bytes({3, 2}));
    CHECK(steps(SchemeRule::WATER_RISE, 3, StepWay::UP, 2, StepEnds::STOP) == bytes({3, 3}));
    CHECK(steps(SchemeRule::WINS, 3, StepWay::UP, 4) == bytes({5, 7, 9, 0}));
    CHECK(steps(SchemeRule::FALL_DAMAGE, 1, StepWay::UP, 1) == bytes({0}));
    // A byte past the last picture shows the last.
    CHECK(shown(SchemeRule::ARTILLERY_MODE, 7) == 1);
    CHECK(shown(SchemeRule::WINS, 4) == 3);
}

TEST_CASE("a crate chance goes by tens to 100, and shows a byte between as the ten below", "[scheme-rules]") {
    CHECK(steps(SchemeRule::WEAPON_CRATES, 90, StepWay::UP, 2) == bytes({100, 0}));
    CHECK(steps(SchemeRule::HEALTH_CRATES, 25, StepWay::UP, 1) == bytes({30}));
    CHECK(steps(SchemeRule::UTILITY_CRATES, 0, StepWay::DOWN, 1) == bytes({100}));
    CHECK(shown(SchemeRule::WEAPON_CRATES, 25) == 20);
    CHECK(shown(SchemeRule::WEAPON_CRATES, 250) == 100);
}

TEST_CASE("the no-crate chance is automatic until its switch is on, then goes by tens", "[scheme-rules]") {
    Body body{};
    body.at(NO_CRATE_CHANCE) = 0xFF;
    CHECK(shown_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE) == 0);
    CHECK_FALSE(scheme_rule_shown(body, SchemeRule::NO_CRATE_CHANCE));
    // An automatic chance has no control to step.
    step_scheme_rule(body, SchemeRule::NO_CRATE_CHANCE, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(NO_CRATE_CHANCE) == 0xFF);
    step_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE, StepWay::DOWN, StepEnds::STOP);
    CHECK(body.at(NO_CRATE_CHANCE) == 0xFF);

    step_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(NO_CRATE_CHANCE) == 0);
    CHECK(shown_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE) == 1);
    CHECK(scheme_rule_shown(body, SchemeRule::NO_CRATE_CHANCE));
    step_scheme_rule(body, SchemeRule::NO_CRATE_CHANCE, StepWay::UP, StepEnds::WRAP);
    step_scheme_rule(body, SchemeRule::NO_CRATE_CHANCE, StepWay::UP, StepEnds::WRAP);
    CHECK(shown_scheme_rule(body, SchemeRule::NO_CRATE_CHANCE) == 20);
    // A set chance stays as it is at the switch's end, and goes round to
    // automatic.
    step_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE, StepWay::UP, StepEnds::STOP);
    CHECK(body.at(NO_CRATE_CHANCE) == 20);
    step_scheme_rule(body, SchemeRule::SET_NO_CRATE_CHANCE, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(NO_CRATE_CHANCE) == 0xFF);
}

TEST_CASE("hazardous objects are a kind and a count, in one byte", "[scheme-rules]") {
    // Eight objects of each kind have bytes of their own.
    CHECK(steps(SchemeRule::OBJECTS, 0, StepWay::UP, 4) == bytes({1, 2, 5, 0}));
    CHECK(shown(SchemeRule::OBJECTS, 5) == 3);
    CHECK(shown(SchemeRule::OBJECT_COUNT, 5) == 8);

    // Any other count is the kind and 4 times its index and 2.
    CHECK(steps(SchemeRule::OBJECT_COUNT, 1, StepWay::UP, 2) == bytes({1 | (4 * 11), 1 | (4 * 12)}));
    CHECK(steps(SchemeRule::OBJECT_COUNT, 2, StepWay::DOWN, 1) == bytes({2 | (4 * 9)}));
    CHECK(steps(SchemeRule::OBJECTS, 1 | (4 * 11), StepWay::UP, 1) == bytes({2 | (4 * 11)}));
    CHECK(shown(SchemeRule::OBJECT_COUNT, 3 | (4 * 11)) == 9);

    // The count's index shows 1 to 29, then by fives to 95, then by tens to
    // 250, and goes round.
    const auto [index, count] = GENERATE(std::pair(1, 1), std::pair(29, 29), std::pair(30, 30), std::pair(31, 35),
                                         std::pair(43, 95), std::pair(44, 100), std::pair(59, 250));
    CAPTURE(index);
    CHECK(shown(SchemeRule::OBJECT_COUNT, static_cast<std::uint8_t>(4 * (index + 2))) == count);
    CHECK(steps(SchemeRule::OBJECT_COUNT, 4 * (59 + 2), StepWay::UP, 1) == bytes({4 * (1 + 2)}));
    CHECK(steps(SchemeRule::OBJECT_COUNT, 4 * (59 + 2), StepWay::UP, 1, StepEnds::STOP) == bytes({4 * (59 + 2)}));

    // A byte the control doesn't write is 8 of the kind in its low bits.
    CHECK(shown(SchemeRule::OBJECTS, 3) == 3);
    CHECK(shown(SchemeRule::OBJECT_COUNT, 3) == 8);
    CHECK(shown(SchemeRule::OBJECT_COUNT, 0xFF) == 8);
}

TEST_CASE("the mine fuse goes 0 to 3 seconds and random, and shows any other byte as 3", "[scheme-rules]") {
    CHECK(steps(SchemeRule::MINE_FUSE, 3, StepWay::UP, 2) == bytes({4, 0}));
    CHECK(steps(SchemeRule::MINE_FUSE, 0, StepWay::DOWN, 1, StepEnds::STOP) == bytes({0}));
    CHECK(shown(SchemeRule::MINE_FUSE, 0) == 0);
    CHECK(shown(SchemeRule::MINE_FUSE, 1) == 1);
    CHECK(shown(SchemeRule::MINE_FUSE, 2) == 2);
    CHECK(shown(SchemeRule::MINE_FUSE, 4) == 4);
    CHECK(shown(SchemeRule::MINE_FUSE, 9) == 3);
    CHECK(steps(SchemeRule::MINE_FUSE, 9, StepWay::UP, 1) == bytes({4}));
}

TEST_CASE("dud mines and the fuse show with mines, the water rise with sudden death", "[scheme-rules]") {
    const auto [objects, mines, count] =
        GENERATE(std::tuple(0, false, false), std::tuple(1, true, true), std::tuple(2, false, true),
                 std::tuple(5, true, true), std::tuple(2 | (4 * 11), false, true));
    CAPTURE(objects);
    const Body body = with(SchemeRule::OBJECTS, static_cast<std::uint8_t>(objects));
    CHECK(scheme_rule_shown(body, SchemeRule::DUD_MINES) == mines);
    CHECK(scheme_rule_shown(body, SchemeRule::MINE_FUSE) == mines);
    CHECK(scheme_rule_shown(body, SchemeRule::OBJECT_COUNT) == count);
    CHECK(scheme_rule_shown(body, SchemeRule::OBJECTS));

    CHECK_FALSE(scheme_rule_shown(with(SchemeRule::SUDDEN_DEATH, 0), SchemeRule::WATER_RISE));
    CHECK(scheme_rule_shown(with(SchemeRule::SUDDEN_DEATH, 3), SchemeRule::WATER_RISE));
}
