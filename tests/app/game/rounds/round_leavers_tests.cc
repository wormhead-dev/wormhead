// SPDX-License-Identifier: GPL-3.0-or-later
// A player who leaves while the others record their turns of an online match
// with simultaneous turns. The leaver's team is still in the match on every
// recording stage, so the turn starts with it in the play-out too, and whoever
// stayed sees the turn they recorded.
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/ids/weapon.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/settings.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using wh::assets::WormheadTurnEndPolicy;
using wh::controls::Devices;
using wh::controls::Key;
using wh::game::RoundInput;
using wh::game::test::MatchAccess;
using wh::game::testing::pick_weapon;
using wh::game::testing::set_key;
using wh::game::testing::StageRig;
using wh::game::testing::team_worms;
using wh::game::testing::WormSeen;
using wh::sim::MatchState;
using wh::sim::Weapon;

namespace {

constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
constexpr std::uint32_t OPPONENT = 3;
constexpr std::uint8_t TURN_SECONDS = 10;
// An Immediate recording ends with its turn, sooner than this.
constexpr int IMMEDIATE_FRAMES = 4000;
constexpr int SETTLE_FRAMES = 500;

// What a player sees of their own turn at one step.
struct TurnSeen {
    std::vector<WormSeen> worms;
    wh::sim::WeaponCounts weapons{};
    std::int32_t gun_delay = 0;
    std::int32_t wind = 0;
    std::uint32_t effects = 0;
    std::uint32_t shower_left = 0;
    std::optional<std::int32_t> time_left;

    friend bool operator==(const TurnSeen&, const TurnSeen&) = default;
};

TurnSeen turn_seen(const MatchState& match, std::uint32_t team) {
    return {.worms = team_worms(match, team),
            .weapons = wh::sim::weapon_counts(match, team),
            .gun_delay = match.data.teams.inventories[0].flags[GUN],
            .wind = match.world.water.wind,
            .effects = match.data.teams.teams.at(team - 1).flags,
            .shower_left = match.round_gate.showers.at(team - 1).left,
            .time_left =
                wh::sim::simultaneous_plays(match, team) ? wh::sim::round_time_left_ms(match, team) : std::nullopt};
}

bool holds_gun(const TurnSeen& seen) {
    return std::ranges::any_of(seen.worms, [](const WormSeen& worm) {
        return worm.has_turn != 0 && worm.weapon == static_cast<std::uint32_t>(Weapon::HANDGUN);
    });
}

int longest_recording(WormheadTurnEndPolicy turn_end) {
    return turn_end == WormheadTurnEndPolicy::SETTLE ? SETTLE_FRAMES : IMMEDIATE_FRAMES;
}

// A round in which `team` looks for the Handgun and then walks, the opponent
// keeps still, and the players of the teams in `left` go away meanwhile. The
// play-out shows `team` every step of its turn as it was recorded. Whether the
// team came to hold the Handgun.
[[nodiscard]] bool play_round(StageRig& rig, std::uint32_t team, int frames, const std::vector<std::uint32_t>& left) {
    constexpr int WALKS_AT = 200;
    constexpr int WALKS_FOR = 30;
    std::vector<TurnSeen> recorded;
    const RoundInput own = rig.record(
        team,
        [&](int step, Devices& devices, const MatchState& match) {
            // The worm to play is chosen first where the scheme allows it.
            set_key(devices, Key::TAB, step == 5);
            if (step > 10) {
                pick_weapon(step, devices, match, team, Weapon::HANDGUN, Key::F3);
            }
            set_key(devices, Key::LEFT, step >= WALKS_AT && step < WALKS_AT + WALKS_FOR);
        },
        [&](const MatchState& match) { recorded.push_back(turn_seen(match, team)); }, frames);
    const RoundInput still = rig.record(
        OPPONENT, [](int /*step*/, Devices& /*devices*/, const MatchState& /*match*/) {},
        [](const MatchState& /*match*/) {}, frames);

    std::size_t step = 0;
    rig.play_on(
        {own, still},
        [&](const MatchState& match) {
            CAPTURE(step);
            if (step < recorded.size()) {
                const TurnSeen& then = recorded[step];
                const TurnSeen now = turn_seen(match, team);
                CAPTURE(now.gun_delay, then.gun_delay, now.wind, then.wind);
                REQUIRE((now == then));
            }
            ++step;
        },
        left);
    REQUIRE(step >= recorded.size());
    for (const std::uint32_t gone : left) {
        CHECK(rig.match().data.teams.teams.at(gone - 1).eliminated != 0);
    }

    return std::ranges::any_of(recorded, holds_gun);
}

}  // namespace

TEST_CASE("a turn plays out as recorded when an ally left meanwhile, a shared weapon's delay included",
          "[game][online][simultaneous]") {
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    const std::uint32_t leaver = GENERATE(1U, 2U);
    const int leaves_in = GENERATE(0, 1);
    CAPTURE(turn_end, leaver, leaves_in);
    const std::uint32_t ally = 3 - leaver;
    StageRig rig({.turn_seconds = TURN_SECONDS, .allies = true, .turn_end = turn_end});
    // The wind leans away from the side the turn's first worm stands on.
    rig.match().settings.wind_bias = 15;
    rig.put_worm(leaver, 1, 60);
    rig.put_worm(ally, 1, 560);
    const int frames = longest_recording(turn_end);
    const auto delay = [&]() -> std::int32_t& { return rig.match().data.teams.inventories[0].flags[GUN]; };
    for (int round = 0; round < leaves_in; ++round) {
        static_cast<void>(play_round(rig, ally, frames, {}));
    }

    // Each ally's turn takes one off the delay, but for the alliance's very
    // first turn. The Handgun is free with the last of them.
    delay() = leaves_in == 0 ? 1 : 2;
    CHECK(play_round(rig, ally, frames, {leaver}));
    CHECK(delay() == 0);

    // From then on one ally's turn counts. Under Settle the worm still holds
    // the Handgun, for its turn may go on from one round to the next.
    delay() = 2;
    const bool held = play_round(rig, ally, frames, {});
    if (turn_end == WormheadTurnEndPolicy::IMMEDIATE) {
        CHECK_FALSE(held);
        CHECK(delay() == 1);
        CHECK(play_round(rig, ally, frames, {}));
        CHECK(delay() == 0);
    }
}

TEST_CASE("a turn plays out as recorded when one or both of a team's two allies left meanwhile",
          "[game][online][simultaneous]") {
    using Teams = std::vector<std::uint32_t>;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    const auto left = GENERATE(Teams{1}, Teams{4}, Teams{1, 4});
    CAPTURE(turn_end, left);
    StageRig rig({.turn_seconds = TURN_SECONDS, .allies = true, .third_ally = true, .turn_end = turn_end});
    const int frames = longest_recording(turn_end);
    rig.match().data.teams.inventories[0].flags[GUN] = 2;
    CHECK(play_round(rig, 2, frames, left));
    rig.match().data.teams.inventories[0].flags[GUN] = 1;
    CHECK(play_round(rig, 2, frames, {}));
}

TEST_CASE("an ally's utilities, crates and choice of worm play out as recorded when the other ally left meanwhile",
          "[game][online][simultaneous]") {
    const auto utility = GENERATE(Weapon::DOUBLE_TIME, Weapon::DAMAGEX2, Weapon::CRATESPY, Weapon::CRATE_SHOWER);
    const std::uint32_t leaver = GENERATE(1U, 2U);
    CAPTURE(utility, leaver);
    const std::uint32_t ally = 3 - leaver;
    StageRig rig({.turn_seconds = TURN_SECONDS, .allies = true});
    rig.match().settings.worm_select = wh::sim::WormSelect::CHOSEN;
    const auto kind = static_cast<std::size_t>(utility);
    auto& stock = rig.match().data.teams.inventories[0];
    stock.counts[kind] = 2;
    stock.counts[GUN] = 3;
    stock.flags[kind] = 0;
    stock.flags[GUN] = 1;
    CHECK(play_round(rig, ally, IMMEDIATE_FRAMES, {leaver}));
    // The ally used its own, and the leaver's is the alliance's again.
    CHECK(rig.match().data.teams.inventories[0].counts[kind] == 1);
    CHECK(rig.match().data.teams.inventories[0].counts[GUN] == 3);
}

TEST_CASE("under Settle a team whose player left stands still until a turn starts or the recordings are over",
          "[game][online][simultaneous]") {
    constexpr int SHORT = 50;
    StageRig rig({.turn_seconds = TURN_SECONDS, .allies = true, .turn_end = WormheadTurnEndPolicy::SETTLE});
    static_cast<void>(play_round(rig, 2, SHORT, {}));
    // The turn is on, and outlasts the next recording.
    REQUIRE(wh::sim::simultaneous_plays(rig.match(), 1));
    const auto recording = rig.record(
        2, [](int /*step*/, Devices& devices, const MatchState& /*match*/) { set_key(devices, Key::LEFT, true); },
        [](const MatchState& /*match*/) {}, SHORT);
    int step = 0;
    rig.play_on({recording},
                [&](const MatchState& match) {
                    CAPTURE(step);
                    CHECK((match.data.teams.teams.at(0).eliminated != 0) == (step >= SHORT));
                    ++step;
                },
                {1});
    CHECK(step > SHORT);
    CHECK(rig.match().data.teams.teams.at(0).eliminated != 0);
}

TEST_CASE("under Settle a player who left does not win a round that ends before their team surrenders",
          "[game][online][simultaneous]") {
    StageRig rig({.turn_seconds = TURN_SECONDS, .turn_end = WormheadTurnEndPolicy::SETTLE});
    constexpr int SHORT = 50;
    rig.play_on(
        {rig.record(
            1, [](int /*step*/, Devices& devices, const MatchState& /*match*/) { set_key(devices, Key::UP, true); },
            [](const MatchState& /*match*/) {}, SHORT)},
        [](const MatchState& /*match*/) {});
    // The other player gives up, on a stage where the leaver still stands.
    bool gave_up = false;
    const RoundInput gives_up = rig.record(
        1,
        [](int step, Devices& devices, const MatchState& /*match*/) {
            set_key(devices, Key::F12, step == 5 || step == 10);
            set_key(devices, Key::SPACE, step == 15);
        },
        [&](const MatchState& match) { gave_up = match.data.teams.teams.at(0).eliminated != 0; }, SETTLE_FRAMES);
    REQUIRE(gave_up);
    rig.play_on({gives_up}, [](const MatchState& /*match*/) {}, {2});
    CHECK(rig.match().data.teams.teams.at(0).eliminated != 0);
    CHECK(rig.match().data.teams.teams.at(1).eliminated != 0);
}

TEST_CASE("every machine plays on alike when an ally leaves an online round, those that only watch too",
          "[game][online][simultaneous]") {
    namespace session = wh::protocol::session;
    constexpr std::size_t LEAVER = 1;
    constexpr std::array<std::size_t, 3> STAY{0, 2, 3};
    constexpr std::uint32_t LEAVES_IN = 1;
    constexpr std::uint32_t ROUNDS = 4;
    constexpr int MOST_TICKS = 1000;
    const auto turn_end = GENERATE(WormheadTurnEndPolicy::SETTLE, WormheadTurnEndPolicy::IMMEDIATE);
    // While it records, or with its turn sent but not yet shown.
    const bool committed = GENERATE(false, true);
    CAPTURE(turn_end, committed);
    // Two allies, their opponent and one who watches.
    wh::game::test::RoundsRules rules;
    rules.turn_end = turn_end;
    rules.allies = true;
    wh::game::test::RoundsRig rig(4, 2, std::size_t{3}, true, rules);
    std::vector<Devices> devices(4);
    std::uint64_t now_ms = 0;
    bool left = false;
    const auto step = [&] {
        for (std::size_t wire = 0; wire < rig.wires.size(); ++wire) {
            if (!left || wire + 1 != LEAVER) {
                rig.wires.at(wire).pump();
            }
        }
        for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
            if (!left || slot != LEAVER) {
                rig.step(slot, now_ms, devices.at(slot));
            }
        }
        now_ms += wh::game::test::FRAME_MS;
    };
    const auto phase = [&](std::size_t slot) {
        return MatchAccess::rounds(*rig.matches.at(slot)).online_round_phase();
    };
    const auto leaves = [&] {
        const auto& own = MatchAccess::rounds(*rig.matches[LEAVER]);
        return own.round_number() == LEAVES_IN &&
               (committed ? phase(0) == session::RoundPhase::REVEALING : own.recording_stage_frames() > 10);
    };
    for (std::uint32_t round = 0; round < ROUNDS; ++round) {
        CAPTURE(round);
        const auto playing = [&](std::size_t slot) {
            return MatchAccess::rounds(*rig.matches.at(slot)).round_number() == round;
        };
        for (int tick = 0; tick < MOST_TICKS && std::ranges::any_of(STAY, playing); ++tick) {
            set_key(devices[0], Key::LEFT, tick > 20 && tick < 60);
            set_key(devices[2], Key::RIGHT, tick > 30 && tick < 50);
            step();
            if (!left && leaves()) {
                rig.wires[LEAVER - 1].host_end.lost();
                rig.wires[LEAVER - 1].client_end.lost();
                left = true;
            }
        }
        for (const std::size_t slot : STAY) {
            CAPTURE(slot);
            REQUIRE_FALSE(playing(slot));
            CHECK(rig.matches.at(slot)->steps() == rig.matches[0]->steps());
            CHECK(rig.matches.at(slot)->checksum() == rig.matches[0]->checksum());
            CHECK(MatchAccess::rounds(*rig.matches.at(slot)).last_round_faults().size() ==
                  (round == LEAVES_IN ? 1U : 0U));
            CHECK(MatchAccess::rounds(*rig.matches.at(slot)).parted_peers().empty());
        }
    }
    CHECK(left);
}
