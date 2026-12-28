// SPDX-License-Identifier: GPL-3.0-or-later
// A team's utilities in a round of an online match with Immediate turn end:
// Low Gravity and Damage x2 are the team's own, so another player's turn goes
// in the play-out as it did on their recording stage.
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/ids/weapon.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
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

constexpr int PICKS_AT = 10;
constexpr int TURNS_AT = 40;
constexpr int USES_AT = 50;
constexpr int ACTS_AT = 80;

// One of `weapon` for `team`, an alliance of its own, from the first turn on;
// none for the others.
void give(MatchState& match, std::uint32_t team, Weapon weapon) {
    const auto kind = static_cast<std::size_t>(weapon);
    for (auto& inventory : match.data.teams.inventories) {
        inventory.counts.at(kind) = 0;
        inventory.flags.at(kind) = 0;
    }
    match.data.teams.inventories.at(team - 1).counts.at(kind) = 1;
}

// Two jumps, one after the other.
void jump_twice(int step, Devices& devices) {
    constexpr int APART = 100;
    set_key(devices, Key::RETURN, step == ACTS_AT || step == ACTS_AT + APART);
}

using Seen = std::vector<std::vector<WormSeen>>;

std::int32_t highest(const Seen& seen, std::size_t worm) {
    std::int32_t top = seen.front().at(worm).y;
    for (const std::vector<WormSeen>& step : seen) {
        top = std::min(top, step.at(worm).y);
    }

    return top;
}

}  // namespace

TEST_CASE("Low Gravity in a round is the team's that uses it", "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = 10});
    rig.put_worm(1, 1, 100);
    rig.put_worm(1, 2, 150);
    rig.put_worm(2, 1, 450);
    rig.put_worm(2, 2, 620);
    give(rig.match(), 1, Weapon::LOWGRAVITY);

    Seen floats;
    const RoundInput light = rig.record(
        1,
        [](int step, Devices& devices, const MatchState& match) {
            if (step >= PICKS_AT && step < TURNS_AT) {
                pick_weapon(step, devices, match, 1, Weapon::LOWGRAVITY, Key::GRAVE);
            }
            if (step == USES_AT || step == USES_AT + 2) {
                set_key(devices, Key::SPACE, step == USES_AT);
            }
            jump_twice(step, devices);
        },
        [&](const MatchState& match) { floats.push_back(worms_seen(match)); });
    Seen jumps;
    const RoundInput heavy = rig.record(
        2, [](int step, Devices& devices, const MatchState& /*match*/) { jump_twice(step, devices); },
        [&](const MatchState& match) { jumps.push_back(worms_seen(match)); });
    // The same jumps, higher for the team with Low Gravity.
    constexpr std::size_t LIGHT_WORM = 0;
    constexpr std::size_t HEAVY_WORM = 2;
    REQUIRE(highest(floats, LIGHT_WORM) < highest(jumps, HEAVY_WORM));

    Seen played;
    rig.play_out({light, heavy}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    REQUIRE(played.size() >= floats.size());
    REQUIRE(played.size() >= jumps.size());
    for (std::size_t step = 0; step < floats.size(); ++step) {
        CAPTURE(step);
        REQUIRE(played[step].at(LIGHT_WORM).y == floats[step].at(LIGHT_WORM).y);
    }
    for (std::size_t step = 0; step < jumps.size(); ++step) {
        CAPTURE(step);
        REQUIRE(played[step].at(HEAVY_WORM).x == jumps[step].at(HEAVY_WORM).x);
        REQUIRE(played[step].at(HEAVY_WORM).y == jumps[step].at(HEAVY_WORM).y);
    }
}

TEST_CASE("Damage x2 in a round doubles only the shots of the team that has it", "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = 10});
    // Each team's worm stands beside a worm of the other's.
    constexpr std::int32_t FIRST_X = 120;
    constexpr std::int32_t SECOND_X = 450;
    constexpr std::int32_t APART = 40;
    rig.put_worm(1, 1, FIRST_X);
    rig.put_worm(2, 2, FIRST_X + APART);
    rig.put_worm(2, 1, SECOND_X);
    rig.put_worm(1, 2, SECOND_X + APART);
    give(rig.match(), 1, Weapon::DAMAGEX2);

    const auto shoot = [](std::uint32_t team) {
        return [team](int step, Devices& devices, const MatchState& match) {
            if (step >= PICKS_AT && step < TURNS_AT) {
                pick_weapon(step, devices, match, team, Weapon::HANDGUN, Key::F3);
            }
            if (step == TURNS_AT || step == TURNS_AT + 1) {
                set_key(devices, Key::RIGHT, step == TURNS_AT);
            }
            if (step == ACTS_AT || step == ACTS_AT + 2) {
                set_key(devices, Key::SPACE, step == ACTS_AT);
            }
        };
    };
    Seen doubled;
    Seen plain;
    const RoundInput first =
        rig.record(1, shoot(1), [&](const MatchState& match) { doubled.push_back(worms_seen(match)); });
    const RoundInput second =
        rig.record(2, shoot(2), [&](const MatchState& match) { plain.push_back(worms_seen(match)); });

    // The worms in the order of the teams: 1.1, 1.2, 2.1, 2.2.
    constexpr std::size_t HIT_BY_SECOND = 1;
    constexpr std::size_t HIT_BY_FIRST = 3;
    const auto lost = [](const Seen& seen, std::size_t worm) {
        return seen.front().at(worm).health - seen.back().at(worm).health;
    };
    const std::int32_t by_first = lost(doubled, HIT_BY_FIRST);
    const std::int32_t by_second = lost(plain, HIT_BY_SECOND);
    REQUIRE(by_second > 0);
    CHECK(by_first > by_second);

    Seen played;
    rig.play_out({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    CHECK(lost(played, HIT_BY_FIRST) == by_first);
    CHECK(lost(played, HIT_BY_SECOND) == by_second);
}

TEST_CASE("Fast Walk in a round is the team's that uses it", "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = 10});
    constexpr std::int32_t FIRST_X = 200;
    constexpr std::int32_t SECOND_X = 600;
    rig.put_worm(1, 1, FIRST_X);
    rig.put_worm(2, 1, SECOND_X);
    give(rig.match(), 1, Weapon::FASTWALK);

    const auto walk = [](int step, Devices& devices) {
        if (step >= ACTS_AT) {
            set_key(devices, Key::LEFT, step < 2 * ACTS_AT);
        }
    };
    Seen fast;
    Seen slow;
    const RoundInput first = rig.record(
        1,
        [&](int step, Devices& devices, const MatchState& match) {
            if (step >= PICKS_AT && step < TURNS_AT) {
                pick_weapon(step, devices, match, 1, Weapon::FASTWALK, Key::GRAVE);
            }
            if (step == USES_AT || step == USES_AT + 2) {
                set_key(devices, Key::SPACE, step == USES_AT);
            }
            walk(step, devices);
        },
        [&](const MatchState& match) { fast.push_back(worms_seen(match)); });
    const RoundInput second = rig.record(
        2, [&](int step, Devices& devices, const MatchState& /*match*/) { walk(step, devices); },
        [&](const MatchState& match) { slow.push_back(worms_seen(match)); });

    const auto walked = [](const Seen& seen, std::size_t worm) {
        return seen.front().at(worm).x - seen.back().at(worm).x;
    };
    constexpr std::size_t FAST_WORM = 0;
    constexpr std::size_t SLOW_WORM = 2;
    REQUIRE(walked(fast, FAST_WORM) > walked(slow, SLOW_WORM));

    Seen played;
    rig.play_out({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    CHECK(walked(played, FAST_WORM) == walked(fast, FAST_WORM));
    CHECK(walked(played, SLOW_WORM) == walked(slow, SLOW_WORM));
}

TEST_CASE("Double Time in a round lengthens only the turn of the team that has it", "[game][online][simultaneous]") {
    constexpr std::uint8_t TURN_SECONDS = 10;
    constexpr std::size_t FRAMES_A_SECOND = 50;
    constexpr int LATE = 15 * 50;
    StageRig rig({.turn_seconds = TURN_SECONDS});
    rig.put_worm(1, 1, 200);
    rig.put_worm(2, 1, 600);
    give(rig.match(), 1, Weapon::DOUBLE_TIME);

    // Both walk when the time of a plain turn has passed, and just before.
    const auto walk = [](int step, Devices& devices, const MatchState& /*match*/) {
        const bool early = step >= LATE / 2 && step < LATE / 2 + 20;
        set_key(devices, Key::LEFT, early || (step >= LATE && step < LATE + 20));
    };
    Seen longer;
    Seen plain;
    const RoundInput first = rig.record(1, walk, [&](const MatchState& match) { longer.push_back(worms_seen(match)); });
    const RoundInput second = rig.record(2, walk, [&](const MatchState& match) { plain.push_back(worms_seen(match)); });
    CHECK(first.frames.size() >= (2 * TURN_SECONDS - 1) * FRAMES_A_SECOND);
    CHECK(second.frames.size() < (TURN_SECONDS + 5) * FRAMES_A_SECOND);

    Seen played;
    rig.play_out({first, second}, [&](const MatchState& match) { played.push_back(worms_seen(match)); });
    REQUIRE(played.size() >= longer.size());
    constexpr std::size_t LONGER_WORM = 0;
    constexpr std::size_t PLAIN_WORM = 2;
    CHECK(longer.back().at(LONGER_WORM).x < longer.at(LATE).at(LONGER_WORM).x);
    for (std::size_t step = 0; step < longer.size(); ++step) {
        CAPTURE(step);
        REQUIRE(played[step].at(LONGER_WORM).x == longer[step].at(LONGER_WORM).x);
    }
    for (std::size_t step = 0; step < plain.size(); ++step) {
        CAPTURE(step);
        REQUIRE(played[step].at(PLAIN_WORM).x == plain[step].at(PLAIN_WORM).x);
    }
    CHECK(played.back().at(PLAIN_WORM).x == plain.back().at(PLAIN_WORM).x);
}
