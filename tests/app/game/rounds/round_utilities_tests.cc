// SPDX-License-Identifier: GPL-3.0-or-later
// A team's utilities in a round of an online match with Immediate turn end:
// Low Gravity and Damage x2 are the team's own, so another player's turn goes
// in the play-out as it did on their recording stage.
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/state/crate.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

using wh::controls::Devices;
using wh::controls::Key;
using wh::game::RoundInput;
using wh::game::testing::pick_weapon;
using wh::game::testing::set_key;
using wh::game::testing::StageRig;
using wh::game::testing::team_worms;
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

namespace {

// Two allies, and an opponent away from the action. The second ally walks
// over the crate at the same step on its stage and in the play-out.
void put_crate(StageRig& rig, Weapon weapon) {
    for (std::uint32_t team = 1; team <= 3; ++team) {
        const auto x = static_cast<std::int32_t>(team) * 100;
        rig.put_worm(team, 1, x);
        rig.put_worm(team, 2, 300 + x);
    }
    for (auto& node : rig.match().objects) {
        if (auto* crate = std::get_if<wh::sim::Crate>(&node.kind)) {
            auto& contents = crate->block.contents;
            contents.kind = wh::sim::CrateKind::UTILITY;
            contents.weapon = weapon;
            contents.amount = 1;
            contents.hidden = wh::sim::CrateReveal::KNOWN;
            crate->entity.block.x = wh::math::Fixed::from_int(225);
            return;
        }
    }
    FAIL("the round needs a crate");
}

void collect(int step, Devices& devices, const MatchState& /*match*/) {
    set_key(devices, Key::RIGHT, (step > 400 && step < 460) || (step >= 880 && step < 900));
}

void idle(int /*step*/, Devices& /*devices*/, const MatchState& /*match*/) {}

void ignore_step(const MatchState& /*match*/) {}

bool in_effect(const MatchState& match, std::uint32_t team, Weapon utility) {
    if (utility == Weapon::DOUBLE_TIME) {
        return match.simultaneous_turns.value().teams.at(team - 1).time_doublings != 0;
    }
    if (utility == Weapon::CRATE_SHOWER) {
        return match.round_gate.showers.at(team - 1).started;
    }
    const auto bit = match.setup.weapons.at(static_cast<std::size_t>(utility)).parameter & 31;
    return (match.data.teams.teams.at(team - 1).flags & (1U << bit)) != 0;
}

// Whether the worm with the turn among `worms` holds `weapon`.
bool in_hand(const std::vector<WormSeen>& worms, Weapon weapon) {
    return std::ranges::any_of(worms, [weapon](const WormSeen& worm) {
        return worm.has_turn != 0 && worm.weapon == static_cast<std::uint32_t>(weapon);
    });
}

// Goes through the weapons of F3 for the Handgun, before the turn's worm
// moves.
void look_for_handgun(int step, Devices& devices, const MatchState& match, std::uint32_t team) {
    if (step >= PICKS_AT && step < TURNS_AT) {
        pick_weapon(step, devices, match, team, Weapon::HANDGUN, Key::F3);
    }
}

}  // namespace

TEST_CASE("allies keep their own automatic utilities from stock and from a crate", "[game][online][simultaneous]") {
    const auto utility = GENERATE(Weapon::DOUBLE_TIME, Weapon::DAMAGEX2, Weapon::CRATESPY, Weapon::CRATE_SHOWER);
    const bool pickup = GENERATE(false, true);
    CAPTURE(utility, pickup);
    StageRig rig({.turn_seconds = 15, .weapon_crates = 100, .allies = true});
    put_crate(rig, utility);
    give(rig.match(), 1, utility);
    auto& stock = rig.match().data.teams.inventories[0];
    const auto kind = static_cast<std::size_t>(utility);
    stock.counts[kind] = pickup ? 0 : 2;
    constexpr int AFTER_PICKUP = 520;
    std::int32_t recorded_time = 0;
    std::int32_t recorded_x = 0;
    int frame = 0;
    const auto first = rig.record(1, idle, ignore_step);
    const auto second = rig.record(2, pickup ? collect : idle, [&](const MatchState& match) {
        if (++frame == AFTER_PICKUP) {
            REQUIRE(in_effect(match, 2, utility));
            recorded_time = wh::sim::round_time_left_ms(match, 2).value();
        }
        recorded_x = team_worms(match, 2).front().x;
    });
    REQUIRE(frame >= AFTER_PICKUP);
    frame = 0;
    std::int32_t played_x = 0;
    rig.play_on({first, second}, [&](const MatchState& match) {
        if (++frame == AFTER_PICKUP) {
            CHECK(in_effect(match, 1, utility) == !pickup);
            CHECK(in_effect(match, 2, utility));
            CHECK(wh::sim::round_time_left_ms(match, 2) == recorded_time);
            if (utility == Weapon::CRATE_SHOWER && !pickup) {
                for (std::size_t index = 0; index < 2; ++index) {
                    CHECK(match.round_gate.showers[index].left < match.settings.crate_limit);
                }
            }
        }
        played_x = team_worms(match, 2).front().x;
    });
    REQUIRE(frame >= AFTER_PICKUP);
    CHECK(played_x == recorded_x);
    CHECK(rig.match().data.teams.inventories[0].counts[kind] == 0);
}

TEST_CASE("an ally can spend a pickup at once or leave it for the next round", "[game][online][simultaneous]") {
    const bool use = GENERATE(false, true);
    StageRig rig({.turn_seconds = 15, .weapon_crates = 100, .allies = true});
    put_crate(rig, Weapon::FASTWALK);
    constexpr auto KIND = static_cast<std::size_t>(Weapon::FASTWALK);
    rig.match().data.teams.inventories[0].flags[KIND] = 0;
    const auto first = rig.record(1, idle, ignore_step);
    const auto second = rig.record(
        2,
        [use](int step, Devices& devices, const MatchState& match) {
            collect(step, devices, match);
            if (use && step >= 500 && step < 530) {
                pick_weapon(step, devices, match, 2, Weapon::FASTWALK, Key::GRAVE);
            }
            set_key(devices, Key::SPACE, use && step == 550);
        },
        ignore_step);
    int frame = 0;
    rig.play_on({first, second}, [&](const MatchState& match) {
        if (++frame == 490) {
            CHECK(wh::sim::weapon_counts(match, 1)[KIND] == 0);
            CHECK(wh::sim::weapon_counts(match, 2)[KIND] == 1);
        }
    });
    REQUIRE(frame >= 490);
    CHECK(rig.match().data.teams.inventories[0].counts[KIND] == (use ? 0 : 1));
}

TEST_CASE("a dropped ally surrenders once the round has opened, its turn over by then",
          "[game][online][simultaneous]") {
    StageRig rig({.allies = true});
    auto& match = rig.match();
    wh::game::RoundPlayback playback(match, {}, 1);
    using wh::sim::MessageId;
    playback.set_leavers(match, {2});
    const auto opening = playback.produce(match);
    REQUIRE(opening.size() == 1);
    CHECK(opening.front().id == MessageId::OPEN_ROUND);
    CHECK((opening.front().payload.at(0) & 0b10) == 0);
    CHECK_FALSE(playback.done());

    // Nothing more until the round has opened.
    CHECK(playback.produce(match).empty());
    match.round_gate.phase = wh::sim::RoundGatePhase::PASSED;
    const auto commands = playback.produce(match);
    REQUIRE(commands.size() == 1);
    CHECK(commands.front().id == MessageId::SURRENDER);
    CHECK(commands.front().payload.at(0) == 2);
    CHECK(playback.done());
}

TEST_CASE("an ally's share is the same on stage and in play when the other ally left while recording",
          "[game][online][simultaneous]") {
    StageRig rig({.allies = true});
    give(rig.match(), 1, Weapon::HANDGUN);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    // The first round's one Handgun is team 1's, whose player leaves while
    // recording. Team 2 looks for the Handgun in vain.
    Seen recorded;
    const auto second = rig.record(
        2, [](int step, Devices& devices, const MatchState& match) { look_for_handgun(step, devices, match, 2); },
        [&](const MatchState& match) { recorded.push_back(team_worms(match, 2)); });
    const auto opponent = rig.record(3, idle, ignore_step);
    REQUIRE(recorded.size() > USES_AT);
    REQUIRE_FALSE(in_hand(recorded.at(USES_AT), Weapon::HANDGUN));

    std::size_t step = 0;
    rig.play_on({second, opponent},
                [&](const MatchState& match) {
                    CAPTURE(step);
                    if (step < recorded.size()) {
                        REQUIRE(team_worms(match, 2) == recorded.at(step));
                    }
                    if (step == USES_AT) {
                        CHECK(wh::sim::weapon_counts(match, 2)[GUN] == 0);
                        CHECK(match.data.teams.teams.at(0).eliminated != 0);
                    }
                    ++step;
                },
                {1});
    REQUIRE(step > USES_AT);
    // What the leaver held is the alliance's again.
    CHECK(rig.match().data.teams.inventories[0].counts[GUN] == 1);
}

TEST_CASE("a player with two teams of one colour plays the first with all the alliance has",
          "[game][online][simultaneous]") {
    StageRig rig({.second_team = true});
    give(rig.match(), 1, Weapon::HANDGUN);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    for (std::uint32_t round = 0; round < 3; ++round) {
        CAPTURE(round);
        Seen recorded;
        const auto first = rig.record(
            1, [](int step, Devices& devices, const MatchState& match) { look_for_handgun(step, devices, match, 1); },
            [&](const MatchState& match) { recorded.push_back(team_worms(match, 1)); });
        const auto opponent = rig.record(3, idle, ignore_step);
        REQUIRE(recorded.size() > USES_AT);
        REQUIRE(in_hand(recorded.at(USES_AT), Weapon::HANDGUN));

        std::size_t step = 0;
        rig.play_on({first, opponent}, [&](const MatchState& match) {
            CAPTURE(step);
            if (step < recorded.size()) {
                REQUIRE(team_worms(match, 1) == recorded.at(step));
            }
            if (step == USES_AT) {
                CHECK(wh::sim::weapon_counts(match, 1)[GUN] == 1);
                CHECK(wh::sim::weapon_counts(match, 2)[GUN] == 0);
            }
            ++step;
        });
        REQUIRE(step > USES_AT);
        CHECK(rig.match().data.teams.inventories[0].counts[GUN] == 1);
    }
}

TEST_CASE("a player's second team of one colour leaves the automatic utilities to the first",
          "[game][online][simultaneous]") {
    const auto utility = GENERATE(Weapon::DOUBLE_TIME, Weapon::DAMAGEX2, Weapon::CRATESPY, Weapon::CRATE_SHOWER);
    CAPTURE(utility);
    StageRig rig({.retreat_on_timeout = true, .utilities_stack = true, .second_team = true});
    REQUIRE(rig.match().settings.retreat_on_timeout);
    REQUIRE(rig.match().settings.utilities_stack);
    give(rig.match(), 1, utility);
    const auto kind = static_cast<std::size_t>(utility);
    rig.match().data.teams.inventories[0].counts[kind] = 2;
    std::int32_t recorded_time = 0;
    std::int32_t recorded_left = 0;
    int frame = 0;
    const auto first = rig.record(1, idle, [&](const MatchState& match) {
        if (++frame == USES_AT) {
            REQUIRE(in_effect(match, 1, utility));
            recorded_time = wh::sim::round_time_left_ms(match, 1).value();
            recorded_left = wh::sim::weapon_counts(match, 1)[kind];
        }
    });
    const auto opponent = rig.record(3, idle, ignore_step);
    REQUIRE(frame >= USES_AT);
    REQUIRE(recorded_left == 1);

    // The second team's turn begins with the first's, on the stage and in the
    // play-out, and ends at once in both. It holds nothing of what the first
    // has left, and uses nothing.
    frame = 0;
    rig.play_on({first, opponent}, [&](const MatchState& match) {
        if (++frame == USES_AT) {
            CHECK(in_effect(match, 1, utility));
            CHECK_FALSE(in_effect(match, 2, utility));
            CHECK(wh::sim::round_time_left_ms(match, 1) == recorded_time);
            CHECK(wh::sim::weapon_counts(match, 1)[kind] == recorded_left);
            CHECK(wh::sim::weapon_counts(match, 2)[kind] == 0);
        }
    });
    REQUIRE(frame >= USES_AT);
    CHECK(rig.match().data.teams.inventories[0].counts[kind] == recorded_left);
}

TEST_CASE("a team with no recording in a round keeps its automatic utilities", "[game][online][simultaneous]") {
    const auto utility = GENERATE(Weapon::DOUBLE_TIME, Weapon::DAMAGEX2, Weapon::CRATESPY, Weapon::CRATE_SHOWER);
    const bool allies = GENERATE(false, true);
    CAPTURE(utility, allies);
    StageRig rig({.retreat_on_timeout = true, .allies = allies});
    REQUIRE(rig.match().settings.retreat_on_timeout);
    give(rig.match(), 1, utility);
    const auto kind = static_cast<std::size_t>(utility);
    const std::uint32_t opponent = allies ? 3 : 2;

    // The first player's machine was left out of the round, so no recording of
    // theirs comes. The utility would be the first team's in this round.
    const auto played = rig.record(opponent, idle, ignore_step);
    bool used = false;
    bool opponent_plays = false;
    rig.play_on({played}, [&](const MatchState& match) {
        used = used || in_effect(match, 1, utility);
        opponent_plays = opponent_plays || wh::sim::simultaneous_plays(match, opponent);
    });
    CHECK(opponent_plays);
    CHECK_FALSE(used);
    CHECK(rig.match().data.teams.inventories[0].counts[kind] == 1);
}

TEST_CASE("only the ally with the last handgun can select it on stage and in play", "[game][online][simultaneous]") {
    StageRig rig({.allies = true});
    give(rig.match(), 1, Weapon::HANDGUN);
    for (std::uint32_t round = 0; round < 3; ++round) {
        CAPTURE(round);
        std::array<Seen, 3> recorded;
        const auto play = [&](std::uint32_t team) {
            return rig.record(
                team,
                [team](int step, Devices& devices, const MatchState& match) {
                    if (team <= 2) {
                        look_for_handgun(step, devices, match, team);
                    }
                },
                [&](const MatchState& match) { recorded.at(team - 1).push_back(team_worms(match, team)); });
        };
        const auto one = play(1);
        const auto two = play(2);
        const auto three = play(3);
        std::size_t step = 0;
        rig.play_on({one, two, three}, [&](const MatchState& match) {
            for (std::uint32_t team = 1; team <= 3; ++team) {
                const auto& stages = recorded.at(team - 1);
                const auto worms = team_worms(match, team);
                CAPTURE(team, step);
                if (step < stages.size()) {
                    REQUIRE(worms == stages.at(step));
                }
                if (step == USES_AT) {
                    const bool gets_shot = team == 1 + round % 2;
                    CHECK(wh::sim::weapon_counts(match, team)[static_cast<std::size_t>(Weapon::HANDGUN)] ==
                          (gets_shot ? 1 : 0));
                    for (const auto& worm : worms) {
                        if (worm.has_turn != 0) {
                            CHECK((worm.weapon == static_cast<std::uint32_t>(Weapon::HANDGUN)) == gets_shot);
                        }
                    }
                }
            }
            ++step;
        });
        REQUIRE(step >= USES_AT);
    }
}
