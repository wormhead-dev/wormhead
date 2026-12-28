// SPDX-License-Identifier: GPL-3.0-or-later
// Whom Low Gravity and Damage x2 reach: everyone in the original game's
// matches, and only the team that used them in a round of an online Immediate
// match.
#include <teams/team_effects.hh>

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/utility_effect.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::int32_t GRAVITY = 0x1000;

TestMatch two_teams() {
    TestMatch match({1, 1});
    match.state.world.water.gravity = GRAVITY;
    return match;
}

// Team 1 has used both.
TestMatch online_match() {
    TestMatch match = two_teams();
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.state.setup.network = true;
    match.state.data.teams.teams[0].flags = LOW_GRAVITY_FLAG | DOUBLE_DAMAGE_FLAG;
    return match;
}

std::int32_t gravity_on(TestMatch& match, ObjectId object) {
    std::int32_t felt = 0;
    match.call(object, [&](auto&, MatchDelivery& delivery) { felt = felt_gravity(delivery.context()); });
    return felt;
}

template <typename T>
std::int32_t gravity_on_new(TestMatch& match, T kind) {
    return gravity_on(match, match.state.objects.add(match.root, std::move(kind)));
}

}  // namespace

TEST_CASE("in a round Low Gravity is the team's that used it", "[team effects]") {
    TestMatch match = online_match();
    CHECK(gravity_on(match, match.worm_id(1, 1)) == GRAVITY / 2);
    CHECK(gravity_on(match, match.worm_id(2, 1)) == GRAVITY);

    // What the team has fired falls as slowly, whoever's worm it flies past.
    for (const std::int32_t team : {1, 2}) {
        const std::int32_t expected = team == 1 ? GRAVITY / 2 : GRAVITY;
        Projectile projectile{};
        projectile.block.launch.team = team;
        CHECK(gravity_on_new(match, projectile) == expected);
        Fire fire{};
        fire.block.launch.team = team;
        CHECK(gravity_on_new(match, fire) == expected);
        AirStrike strike{};
        strike.block.launch.team = team;
        CHECK(gravity_on_new(match, strike) == expected);
    }

    // A crate is nobody's, and nothing is handled between two objects.
    CHECK(gravity_on_new(match, Crate{}) == GRAVITY);
    CHECK(felt_gravity(match.state) == GRAVITY);
}

TEST_CASE("in a round Damage x2 is the team's that used it", "[team effects]") {
    const TestMatch match = online_match();
    CHECK(damage_multiplier(match.state, 1) == 2);
    CHECK(damage_multiplier(match.state, 2) == 1);
    CHECK(damage_multiplier(match.state, 0) == 1);
    CHECK(damage_multiplier(match.state, static_cast<std::int32_t>(match.state.data.teams.teams.size()) + 1) == 1);
}

TEST_CASE("Damage x2 used in a round doesn't set the whole match's damage", "[team effects]") {
    const auto after_use = [](TestMatch match) {
        match.state.data.frame.movement_speed = 1;
        const UtilityEffect effect{.team = 1, .code = Weapon::DAMAGEX2};
        match.deliver(match.root, Message{.id = UtilityEffect::ID, .payload = encode(effect), .size = PAYLOAD_SIZE});
        return match.state.data.frame.movement_speed;
    };
    CHECK(after_use(online_match()) == 1u);
    CHECK(after_use(two_teams()) == 2u);
}

TEST_CASE("without rounds both hold for the whole match", "[team effects]") {
    TestMatch match = two_teams();
    match.state.data.teams.teams[0].flags = LOW_GRAVITY_FLAG | DOUBLE_DAMAGE_FLAG;
    match.state.data.frame.movement_speed = 2;
    CHECK(gravity_on(match, match.worm_id(1, 1)) == GRAVITY);
    CHECK(gravity_on(match, match.worm_id(2, 1)) == GRAVITY);
    CHECK(damage_multiplier(match.state, 1) == 2);
    CHECK(damage_multiplier(match.state, 2) == 2);
    CHECK(damage_multiplier(match.state, 0) == 2);
}
