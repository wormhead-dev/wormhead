// SPDX-License-Identifier: GPL-3.0-or-later
// The shots of WORMHEAD's IMMEDIATE turn end that are still in play once
// their turn is over: whose they are, and when one has missed.
#include <match/send.hh>
#include <turn/immediate_shots.hh>
#include <worms/worm.hh>

#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <type_traits>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

TestMatch immediate_match() {
    TestMatch match({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    ManagerTurnBlock& turn = match.manager().turn;
    turn.team = 1;
    turn.worm = 1;
    turn.last_team = 1;
    turn.last_worm = 1;
    return match;
}

// A projectile in flight.
ObjectId add_shot(TestMatch& match) { return match.state.objects.add(match.root, Projectile{}); }

// Team 1's worm fires, and `object` is what flies.
void fire(TestMatch& match, ObjectId object) {
    start_immediate_shot(match.state, 1, 1);
    const ImmediateShotScope scope(match.state, 1, 1);
    keep_immediate_shot_object(match.state, object);
}

template <typename T>
void send(TestMatch& match, const T& message) {
    match.call(match.root, [&](auto&, MatchDelivery& delivery) { send_manager(delivery, message); });
}

// Team 2's worm loses health to what `object` did.
void hurt_by(TestMatch& match, ObjectId object, std::int32_t amount) {
    const ImmediateShotScope scope(match.state, object);
    match.record(2, 1).health -= amount;
    send(match, HealthLost{.team = 2, .worm = 1, .amount = amount, .counts = 1});
}

}  // namespace

TEST_CASE("only an Immediate match keeps its shots, and only a worm's", "[immediate shots]") {
    TestMatch match = immediate_match();
    start_immediate_shot(match.state, 0, 1);
    start_immediate_shot(match.state, 7, 1);
    start_immediate_shot(match.state, 1, 0);
    start_immediate_shot(match.state, 1, 9);
    CHECK(match.state.immediate_shots.turns.empty());
    CHECK(match.record(1, 1).shots_fired == 0u);

    match.state.wormhead_rules.value().turn_end = WormheadTurnEndPolicy::SETTLE;
    start_immediate_shot(match.state, 1, 1);
    CHECK(match.state.immediate_shots.turns.empty());
}

TEST_CASE("a worm's shots of an earlier turn are not its present turn's", "[immediate shots]") {
    TestMatch match = immediate_match();
    const ObjectId first = add_shot(match);
    fire(match, first);
    close_immediate_shot_turns(match.state);
    const ObjectId second = add_shot(match);
    fire(match, second);
    start_immediate_shot(match.state, 1, 2);
    start_immediate_shot(match.state, 2, 1);
    REQUIRE(match.state.immediate_shots.turns.size() == 4);
    CHECK(match.record(1, 1).shots_fired == 2u);

    // The late shot hurts: it is the shooter's, but not in this turn.
    hurt_by(match, first, 30);
    CHECK(match.record(1, 1).damage_to_enemies == 30u);
    CHECK(match.record(1, 1).most_damage_in_a_turn == 30);
    CHECK(match.manager().turn.damage_dealt == 0u);

    // The present turn's own counts in it.
    hurt_by(match, second, 20);
    CHECK(match.record(1, 1).damage_to_enemies == 50u);
    CHECK(match.record(1, 1).most_damage_in_a_turn == 30);
    CHECK(match.manager().turn.damage_dealt == 20u);
    CHECK(match.manager().turn.highest_damage == 20u);

    // Each worm of a team has its own.
    {
        const ImmediateShotScope scope(match.state, 1, 2);
        CHECK(immediate_damage_source(match.state) == &match.state.immediate_shots.turns.at(2));
    }

    // One nobody shot is nobody's late hit.
    record_immediate_shot_damage(match.state, 10, false);
    CHECK(match.record(1, 1).most_damage_in_a_turn == 30);
}

TEST_CASE("a shot has missed once nothing of it is left after its turn", "[immediate shots]") {
    TestMatch match = immediate_match();
    const ObjectId hits = add_shot(match);
    const ObjectId misses = add_shot(match);
    const ObjectId gone = add_shot(match);
    fire(match, hits);
    fire(match, misses);
    fire(match, gone);
    hurt_by(match, hits, 10);

    // Its turn may still give a shot something to hurt with.
    match.state.objects.at(gone).removed = true;
    finish_immediate_shots(match.state);
    CHECK(match.record(1, 1).shots_missed == 0u);
    close_immediate_shot_turns(match.state);
    CHECK(match.record(1, 1).shots_missed == 1u);
    CHECK(match.state.immediate_shots.turns.at(0).shots.size() == 2);

    match.state.objects.at(hits).removed = true;
    finish_immediate_shots(match.state);
    CHECK(match.record(1, 1).shots_missed == 1u);
    REQUIRE(match.state.immediate_shots.turns.size() == 1);

    // What still flies as the round ends has missed.
    finish_immediate_round_shots(match.state);
    CHECK(match.record(1, 1).shots_missed == 2u);
    CHECK(match.state.immediate_shots.turns.empty());
}

TEST_CASE("a shot is not over while its rain falls or its effects run", "[immediate shots]") {
    TestMatch match = immediate_match();
    start_immediate_shot(match.state, 1, 1);
    const std::uint32_t shot = match.state.immediate_shots.turns.at(0).shots.at(0).id;
    {
        const ImmediateShotScope scope(match.state, 1, 1);
        send(match, Rain{.count = 2, .interval_ms = 100, .weapon = Weapon::BAZOOKA, .parameter = 1});
    }

    CHECK(match.state.immediate_shots.rain_shot == shot);
    close_immediate_shot_turns(match.state);
    REQUIRE(match.state.immediate_shots.turns.size() == 1);

    // A rain of nothing.
    {
        const ImmediateShotScope scope(match.state, shot);
        send(match, Rain{.count = 0, .interval_ms = 100, .weapon = Weapon::BAZOOKA, .parameter = 1});
        CHECK(match.state.immediate_shots.rain_shot == 0u);
        finish_immediate_shots(match.state);
        CHECK(match.state.immediate_shots.turns.size() == 1);
    }

    finish_immediate_shots(match.state);
    CHECK(match.state.immediate_shots.turns.empty());
    CHECK(match.record(1, 1).shots_missed == 1u);

    // An effect of a shot that is over is nobody's.
    const ImmediateShotScope late(match.state, shot);
    CHECK(immediate_damage_source(match.state) == nullptr);
    fire(match, add_shot(match));
    CHECK(immediate_damage_source(match.state) == nullptr);
}

TEST_CASE("the checksum of the shots tells their turns and hits apart", "[immediate shots]") {
    TestMatch match = immediate_match();
    // An object that has gone leaves its place among the others empty.
    const ObjectId gone = add_shot(match);
    const ObjectId shot = add_shot(match);
    match.state.objects.remove(gone);
    fire(match, shot);
    const auto checksum = [&] { return immediate_shots_checksum(snapshot_immediate_shots(match.state)); };
    const std::uint32_t fired = checksum();
    CHECK(fired != 0u);
    match.state.immediate_shots.turns.at(0).shots.at(0).hit = true;
    const std::uint32_t hit = checksum();
    CHECK(hit != fired);
    match.state.immediate_shots.turns.at(0).closed = true;
    CHECK(checksum() != hit);
    CHECK(immediate_shots_checksum(ImmediateShots{}) == 0u);
}

TEST_CASE("a worm's fall after a shot stays the shot's until the worm lies still", "[immediate shots]") {
    TestMatch match = immediate_match();
    const ObjectId victim = match.worm_id(2, 1);
    fire(match, victim);
    const auto become = [&](WormState state) {
        match.call(victim, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                set_state(object, state, delivery);
            }
        });
        return match.state.immediate_shots.turns.at(0).shots.at(0).objects;
    };
    CHECK(become(WormState::TUMBLING) == std::vector{victim});
    CHECK(become(WormState::KNOCKED) == std::vector{victim});
    CHECK(become(WormState::IDLE).empty());
}

TEST_CASE("a weapon that fires several times to end a turn is one Immediate shot", "[immediate shots]") {
    TestMatch match = immediate_match();
    match.state.setup.weapons[1].ends_turn = 1;
    const auto used = [&](std::int32_t shots, std::int32_t burst_shots) {
        send(match, WeaponUsed{.team = 1,
                               .worm = 1,
                               .shots = shots,
                               .shot_limit = shots,
                               .burst_shots = burst_shots,
                               .weapon = Weapon::BAZOOKA});
        return match.record(1, 1).shots_fired;
    };
    CHECK(used(2, 1) == 0u);
    CHECK(used(1, 2) == 0u);
    CHECK(used(1, 1) == 1u);
    match.state.settings.shots_keep_turn = true;
    CHECK(used(2, 1) == 2u);
    match.state.setup.weapons[1].ends_turn = 0;
    CHECK(used(1, 1) == 2u);
}
