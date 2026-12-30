// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's rising water (rising_water.cc): the scheme's schedule in both turn
// modes and with both turn ends, beside sudden death's rise and the Nuclear
// Test's, and what becomes of a rise that still goes on when the next comes.
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/round_gate.hh>

#include <wh/sim/match.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::int32_t ORIGINALS_LOGIC_VERSION = 500;
constexpr std::int32_t WATER_LEVEL = 900;
constexpr int SECOND = 50;

struct TurnKind {
    WormheadTurnMode mode = WormheadTurnMode::SEQUENTIAL;
    WormheadTurnEndPolicy end = WormheadTurnEndPolicy::SETTLE;
};

TurnKind any_turn_kind() {
    return GENERATE(TurnKind{WormheadTurnMode::SEQUENTIAL, WormheadTurnEndPolicy::SETTLE},
                    TurnKind{WormheadTurnMode::SEQUENTIAL, WormheadTurnEndPolicy::IMMEDIATE},
                    TurnKind{WormheadTurnMode::SIMULTANEOUS, WormheadTurnEndPolicy::SETTLE},
                    TurnKind{WormheadTurnMode::SIMULTANEOUS, WormheadTurnEndPolicy::IMMEDIATE});
}

// Two teams before their match's first turn, in a calm wind, with the scheme's
// `water`.
TestMatch match_with(const std::optional<WormheadRisingWaterRule>& water, const TurnKind& kind = {}) {
    TestMatch match({1, 1});
    Settings& settings = match.state.settings;
    settings.logic_version = WORMHEAD_LOGIC_VERSION;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.fixed_wind = true;
    settings.turn_seconds = 30;
    match.state.wormhead_rules = WormheadRules{.turn_mode = kind.mode, .turn_end = kind.end, .rising_water = water};
    ManagerFrameBlock& frame = match.manager().frame;
    frame.team_count = 2;
    frame.water_rise_progress = -1;
    frame.quake_progress = -1;
    frame.flash_progress = -1;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_end_phase = 1;
    turn.scheduler_team_count = 2;
    turn.cursors.teams[0] = 1;
    turn.cursors.teams[1] = 2;
    return match;
}

std::int32_t water_level(const TestMatch& match) { return match.state.data.frame.water_level; }

void play(TestMatch& match, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
        step(match.state, {});
    }
}

void play_until_turn_starts(TestMatch& match) {
    const ManagerTurnBlock& turn = match.manager().turn;
    for (int frame = 0; turn.team == 0 && frame < 10 * SECOND; ++frame) {
        play(match, 1);
    }

    REQUIRE(turn.team != 0);
}

template <typename F>
void on_manager(TestMatch& match, const F& act) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            act(object, delivery);
        }
    });
}

void update(TestMatch& match) {
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
}

void finish_turn(TestMatch& match) {
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_turn(manager, delivery); });
    match.manager().turn.turn_end_phase = 1;
}

void raise_water(TestMatch& match, std::int32_t pixels, std::int32_t seconds) {
    match.deliver(match.root,
                  Message{.id = MessageId::WATER_RISE, .payload = payload_of({pixels, seconds}), .size = PAYLOAD_SIZE});
}

// How far the water rises before each of the next `turns` turns: from the end
// of the turn before to two seconds into the turn, since an Immediate turn
// starts while the water rises.
std::vector<std::int32_t> rises_before_turns(TestMatch& match, int turns) {
    std::vector<std::int32_t> rises;
    for (int turn = 0; turn < turns; ++turn) {
        const std::int32_t before = water_level(match);
        play_until_turn_starts(match);
        play(match, 2 * SECOND);
        rises.push_back(before - water_level(match));
        finish_turn(match);
    }

    return rises;
}

}  // namespace

TEST_CASE("the water rises on the scheme's schedule in either turn mode and with either turn end", "[rising water]") {
    const TurnKind kind = any_turn_kind();
    CAPTURE(kind.mode, kind.end);
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 2, .interval = 3, .rise_pixels = 30}, kind);
    // Before the first turn, and after each of the seven that follow.
    CHECK(rises_before_turns(match, 9) == std::vector{0, 0, 30, 0, 0, 30, 0, 0, 30});
    CHECK(water_level(match) == WATER_LEVEL - 90);
}

TEST_CASE("a schedule from turn 0 raises the water before the first turn", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 20});
    CHECK(rises_before_turns(match, 3) == std::vector{20, 20, 20});
}

TEST_CASE("Settle waits for the scheme's rise, and an Immediate turn starts while the water rises", "[rising water]") {
    const TurnKind kind = any_turn_kind();
    CAPTURE(kind.mode, kind.end);
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 50}, kind);
    const ManagerTurnBlock& turn = match.manager().turn;
    for (int frame = 0; turn.team == 0 && water_level(match) > WATER_LEVEL - 50 && frame < 2 * SECOND; ++frame) {
        play(match, 1);
    }

    CHECK((turn.team == 0) == (kind.end == WormheadTurnEndPolicy::SETTLE));
    play(match, 2 * SECOND);
    CHECK(turn.team != 0);
    CHECK(water_level(match) == WATER_LEVEL - 50);
}

TEST_CASE("the water waits for the worms to be placed, and a turn that places one doesn't count", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 20});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.cursors.placing_worms = 1;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    update(match);
    // Team 1's turn to place its worm.
    CHECK(turn.team == 1);
    CHECK(turn.turn_number == 0);
    CHECK(match.manager().frame.water_rise_progress == -1);

    match.record(1, 1).control_state = WormState::IDLE;
    finish_turn(match);
    CHECK(rises_before_turns(match, 2) == std::vector{20, 20});
    CHECK(turn.turn_number == 2);
}

TEST_CASE("sudden death's rise and the scheme's are one rise of both amounts", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 1, .interval = 2, .rise_pixels = 30});
    Settings& settings = match.state.settings;
    settings.water_rise_per_turn = 5;
    settings.sudden_death_health_drop = 10;
    match.manager().turn.sudden_death = 1;
    // Sudden death raises the water after every turn, and its health drop
    // comes once each time.
    CHECK(rises_before_turns(match, 4) == std::vector{0, 35, 5, 35});
    CHECK(match.record(1, 1).health == 70);
}

TEST_CASE("the water that is still rising when a turn ends at once goes on with the next rise", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 50},
                                 {.end = WormheadTurnEndPolicy::IMMEDIATE});
    for (int turn = 0; turn < 4; ++turn) {
        play(match, SECOND / 5);
        REQUIRE(match.manager().turn.team != 0);
        finish_turn(match);
    }

    // The rise after the fourth turn is the fifth.
    play(match, 2 * SECOND);
    CHECK(match.state.scheduled_rises == 5);
    CHECK(water_level(match) == WATER_LEVEL - 250);
}

TEST_CASE("the scheme's rise leaves the Nuclear Test's the whole seconds it has left", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 1, .interval = 1, .rise_pixels = 40},
                                 {.end = WormheadTurnEndPolicy::IMMEDIATE});
    play(match, SECOND);
    raise_water(match, 80, 8);
    play(match, 5 * SECOND / 2);
    CHECK(water_level(match) < WATER_LEVEL);
    CHECK(water_level(match) > WATER_LEVEL - 80);
    finish_turn(match);
    // Of its eight seconds five and a half are left, so five.
    play(match, 4 * SECOND);
    CHECK(water_level(match) > WATER_LEVEL - 120);
    play(match, 3 * SECOND / 2);
    CHECK(water_level(match) == WATER_LEVEL - 120);
}

TEST_CASE("a match without rising water loses the rest of a rise that another takes the place of", "[rising water]") {
    TestMatch match = match_with(std::nullopt, {.end = WormheadTurnEndPolicy::IMMEDIATE});
    play(match, SECOND);
    raise_water(match, 50, 1);
    raise_water(match, 30, 1);
    play(match, 2 * SECOND);
    CHECK(water_level(match) == WATER_LEVEL - 30);
}

TEST_CASE("the water stops at the map's top, however much a scheme asks for", "[rising water]") {
    constexpr std::int32_t MOST = std::numeric_limits<std::int32_t>::max();
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = MOST},
                                 {.end = WormheadTurnEndPolicy::IMMEDIATE});
    match.state.settings.water_rise_per_turn = 100;
    match.manager().turn.sudden_death = 1;
    CHECK(rises_before_turns(match, 2) == std::vector{WATER_LEVEL, 0});

    // The same while the water still rises. So high a rise ends a pixel short,
    // as the original's own would.
    TestMatch rising = match_with(WormheadRisingWaterRule{.first_turn = 1, .interval = 1, .rise_pixels = MOST},
                                  {.end = WormheadTurnEndPolicy::IMMEDIATE});
    play(rising, SECOND);
    raise_water(rising, 80, 8);
    play(rising, SECOND);
    finish_turn(rising);
    play(rising, 8 * SECOND);
    CHECK(water_level(rising) == 1);
}

TEST_CASE("a schedule past the last turn a match can count to never comes due again", "[rising water]") {
    constexpr std::int32_t LAST = std::numeric_limits<std::int32_t>::max();
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = LAST - 1, .interval = LAST, .rise_pixels = 10});
    CHECK(rises_before_turns(match, 1) == std::vector{0});
    match.manager().turn.turn_number = LAST - 1;
    CHECK(rises_before_turns(match, 1) == std::vector{10});
    CHECK(match.state.scheduled_rises == 1);
}

TEST_CASE("the water starts to rise before an online Immediate match waits for its round", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 50},
                                 {.mode = WormheadTurnMode::SIMULTANEOUS, .end = WormheadTurnEndPolicy::IMMEDIATE});
    match.state.setup.network = true;
    const ManagerFrameBlock& frame = match.manager().frame;
    update(match);
    CHECK(frame.water_rise_progress == 0);
    CHECK_FALSE(round_waiting(match.state));

    // The match waits for the round to open however long it takes, and the
    // water rises once.
    for (int waited = 0; waited < SECOND; ++waited) {
        update(match);
        CHECK(round_waiting(match.state));
    }

    CHECK(match.state.scheduled_rises == 1);
    const Command open = open_round(ALL_ROUND_TEAMS);
    match.deliver(match.root, Message{.id = open.id, .payload = open.payload, .size = open.size});
    play(match, 2 * SECOND);
    CHECK(match.manager().turn.team != 0);
    CHECK(water_level(match) == WATER_LEVEL - 50);
}

TEST_CASE("only WORMHEAD's logic version plays the scheme's schedule", "[rising water]") {
    TestMatch match = match_with(WormheadRisingWaterRule{.first_turn = 0, .interval = 1, .rise_pixels = 20});
    match.state.settings.logic_version = ORIGINALS_LOGIC_VERSION;
    CHECK(rises_before_turns(match, 2) == std::vector{0, 0});
    CHECK(match.state.scheduled_rises == 0);

    TestMatch no_rules = match_with(std::nullopt);
    no_rules.state.wormhead_rules.reset();
    CHECK(rises_before_turns(no_rules, 2) == std::vector{0, 0});
}
