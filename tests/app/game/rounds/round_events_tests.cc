// SPDX-License-Identifier: GPL-3.0-or-later
// What happens to more than one team in a round of an online match with
// Immediate turn end, once the turns recorded apart are played together: the
// teams shoot each other, go for the same crate, and come to sudden death.
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/ids/weapon.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

using wh::controls::Devices;
using wh::controls::Key;
using wh::game::RoundInput;
using wh::game::testing::pick_weapon;
using wh::game::testing::set_key;
using wh::game::testing::StageRig;
using wh::game::testing::worms_seen;
using wh::game::testing::WormSeen;
using wh::sim::MatchState;
using wh::sim::Weapon;

namespace {

using Seen = std::vector<std::vector<WormSeen>>;

// The worms in the order of the teams: 1.1, 1.2, 2.1, 2.2.
constexpr std::size_t FIRST = 0;
constexpr std::size_t SECOND = 2;

// The scheme's sudden deaths.
constexpr std::uint8_t NUCLEAR_TEST = 1;
constexpr std::uint8_t HEALTH_DROPS = 2;

std::int32_t lost(const Seen& seen, std::size_t worm) {
    return seen.front().at(worm).health - seen.back().at(worm).health;
}

RoundInput stands_still(StageRig& rig, std::uint32_t team) {
    return rig.record(
        team, [](int /*step*/, Devices& /*devices*/, const MatchState& /*match*/) {},
        [](const MatchState& /*match*/) {});
}

struct Shot {
    Weapon weapon;
    Key group;  // the weapon's key
    Key way;    // the way the worm turns
    int fires_at;
    int held;  // frames the fire key stays down
};

auto shoots(std::uint32_t team, const Shot& shot) {
    return [=](int step, Devices& devices, const MatchState& match) {
        constexpr int PICKS_AT = 10;
        constexpr int TURNS_AT = 40;
        if (step >= PICKS_AT && step < TURNS_AT) {
            pick_weapon(step, devices, match, team, shot.weapon, shot.group);
        }
        if (step == TURNS_AT || step == TURNS_AT + 1) {
            set_key(devices, shot.way, step == TURNS_AT);
        }
        if (step == shot.fires_at || step == shot.fires_at + shot.held) {
            set_key(devices, Key::SPACE, step == shot.fires_at);
        }
    };
}

std::optional<std::int32_t> crate_at(const MatchState& match) {
    for (const auto& node : match.objects) {
        const auto* const crate = std::get_if<wh::sim::Crate>(&node.kind);
        if (crate != nullptr && !node.removed) {
            return crate->entity.block.x.whole();
        }
    }

    return std::nullopt;
}

}  // namespace

TEST_CASE("teams whose shots cross in one round are both hurt", "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = 10});
    rig.put_worm(1, 1, 300);
    rig.put_worm(1, 2, 60);
    rig.put_worm(2, 1, 420);
    rig.put_worm(2, 2, 620);
    Seen of_first;
    Seen of_second;
    const RoundInput first = rig.record(1, shoots(1, {Weapon::BAZOOKA, Key::F1, Key::RIGHT, 100, 14}),
                                        [&](const MatchState& match) { of_first.push_back(worms_seen(match)); });
    const RoundInput second = rig.record(2, shoots(2, {Weapon::BAZOOKA, Key::F1, Key::LEFT, 100, 14}),
                                         [&](const MatchState& match) { of_second.push_back(worms_seen(match)); });
    REQUIRE(lost(of_first, SECOND) > 0);
    REQUIRE(lost(of_second, FIRST) > 0);

    Seen played;
    rig.play_on({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    CHECK(lost(played, SECOND) >= lost(of_first, SECOND));
    CHECK(lost(played, FIRST) >= lost(of_second, FIRST));
}

TEST_CASE("a worm hurt in a round goes on with its turn when the scheme says so", "[game][online][simultaneous]") {
    const bool hurt_keeps_turn = GENERATE(false, true);
    CAPTURE(hurt_keeps_turn);
    StageRig rig({.turn_seconds = 15, .hurt_keeps_turn = hurt_keeps_turn});
    REQUIRE(rig.match().settings.hurt_keeps_turn == hurt_keeps_turn);
    rig.put_worm(1, 1, 400);
    rig.put_worm(1, 2, 100);
    rig.put_worm(2, 1, 440);
    rig.put_worm(2, 2, 620);

    // The second team's worm shoots once it lies still again.
    constexpr std::size_t SHOOTS_BACK_AT = 500;
    Seen of_first;
    Seen of_second;
    const RoundInput first = rig.record(1, shoots(1, {Weapon::HANDGUN, Key::F3, Key::RIGHT, 100, 2}),
                                        [&](const MatchState& match) { of_first.push_back(worms_seen(match)); });
    const RoundInput second =
        rig.record(2, shoots(2, {Weapon::HANDGUN, Key::F3, Key::LEFT, static_cast<int>(SHOOTS_BACK_AT), 2}),
                   [&](const MatchState& match) { of_second.push_back(worms_seen(match)); });
    REQUIRE(lost(of_first, SECOND) > 0);
    REQUIRE(of_second.at(SHOOTS_BACK_AT).at(SECOND).shots > 0);

    Seen played;
    rig.play_on({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    CHECK(lost(played, SECOND) == lost(of_first, SECOND));
    const bool shot_back = played.size() > SHOOTS_BACK_AT && played[SHOOTS_BACK_AT].at(SECOND).shots > 0;
    CHECK(shot_back == hurt_keeps_turn);
}

TEST_CASE("a crate two teams go for in one round is the one's that gets there first", "[game][online][simultaneous]") {
    constexpr std::uint8_t ALWAYS = 100;
    constexpr int LANDED_AT = 400;
    StageRig rig({.turn_seconds = 15, .weapon_crates = ALWAYS});
    const std::optional<std::int32_t> crate = crate_at(rig.match());
    REQUIRE(crate);

    // One comes from each side, the first team's worm from nearer.
    rig.put_worm(1, 1, crate.value() - 25);
    rig.put_worm(2, 1, crate.value() + 45);
    const auto walks = [](Key way) {
        return [way](int step, Devices& devices, const MatchState& match) {
            set_key(devices, way, step >= LANDED_AT && crate_at(match).has_value());
        };
    };
    const auto taken_by = [](const MatchState& match) {
        std::vector<std::uint32_t> teams;
        for (std::uint32_t team = 1; team <= StageRig::PLAYERS; ++team) {
            if (std::ranges::any_of(match.data.teams.teams.at(team - 1).worms,
                                    [](const auto& worm) { return worm.pickups_kind_1 != 0; })) {
                teams.push_back(team);
            }
        }
        return teams;
    };
    std::vector<std::uint32_t> taken;
    const auto watch = [&](const MatchState& match) { taken = taken_by(match); };
    const RoundInput nearer = rig.record(1, walks(Key::RIGHT), watch);
    REQUIRE(taken == std::vector<std::uint32_t>{1});
    const RoundInput farther = rig.record(2, walks(Key::LEFT), watch);
    REQUIRE(taken == std::vector<std::uint32_t>{2});
    rig.play_on({nearer, farther}, watch);
    CHECK(taken == std::vector<std::uint32_t>{1});
}

TEST_CASE("a round of sudden death plays out as it was recorded", "[game][online][simultaneous]") {
    const std::uint8_t kind = GENERATE(NUCLEAR_TEST, HEALTH_DROPS);
    CAPTURE(kind);
    StageRig rig({.turn_seconds = 5, .round_seconds = std::uint8_t{8}, .sudden_death = kind});
    rig.put_worm(1, 1, 100);
    rig.put_worm(1, 2, 150);
    rig.put_worm(2, 1, 450);
    rig.put_worm(2, 2, 620);
    const auto sudden_death = [&] {
        return rig.match().objects.get<wh::sim::Manager>(rig.match().objects.root()).turn.sudden_death != 0;
    };
    const auto unseen = [](const MatchState& /*match*/) {};
    constexpr int MOST_ROUNDS = 5;
    for (int round = 0; round < MOST_ROUNDS && !sudden_death(); ++round) {
        rig.play_on({stands_still(rig, 1), stands_still(rig, 2)}, unseen);
    }

    REQUIRE(sudden_death());
    for (int round = 0; round < 3; ++round) {
        CAPTURE(round);
        const std::int32_t water = rig.match().data.frame.water_level;
        const auto walks = [](int step, Devices& devices, const MatchState& /*match*/) {
            constexpr int WALKS_AT = 100;
            constexpr int STOPS_AT = 130;
            set_key(devices, Key::RIGHT, step >= WALKS_AT && step < STOPS_AT);
        };
        Seen of_first;
        Seen of_second;
        const RoundInput first =
            rig.record(1, walks, [&](const MatchState& match) { of_first.push_back(worms_seen(match)); });
        const RoundInput second =
            rig.record(2, walks, [&](const MatchState& match) { of_second.push_back(worms_seen(match)); });
        Seen played;
        rig.play_on({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
        CHECK(rig.match().data.frame.water_level < water);
        REQUIRE(played.size() >= of_first.size());
        REQUIRE(played.size() >= of_second.size());
        for (std::size_t step = 0; step < of_first.size(); ++step) {
            CAPTURE(step);
            for (const std::size_t worm : {FIRST, FIRST + 1}) {
                REQUIRE(played[step].at(worm) == of_first[step].at(worm));
            }
        }
        for (std::size_t step = 0; step < of_second.size(); ++step) {
            CAPTURE(step);
            for (const std::size_t worm : {SECOND, SECOND + 1}) {
                REQUIRE(played[step].at(worm) == of_second[step].at(worm));
            }
        }
    }
}
