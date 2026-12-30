// SPDX-License-Identifier: GPL-3.0-or-later
// Whole matches of online Immediate rounds as they are really played: every
// machine has a clock and a frame rate of its own, the links are slow, and the
// players do a bit of everything until somebody has won. A recording of one
// plays it again.
#include <rounds/match_trace.hh>
#include <rounds/restless_player.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>
#include <wh/sim/match/round_results.hh>

#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace {

using wh::controls::Devices;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;
using wh::game::testing::MatchTrace;
using wh::game::testing::RestlessPlayer;

// A machine's match before one of the rounds.
struct AtGate {
    std::size_t steps = 0;
    std::uint32_t checksum = 0;

    friend bool operator==(const AtGate&, const AtGate&) = default;
};

constexpr std::size_t PEERS = 3;
constexpr std::uint8_t ROUND_SECONDS = 25;

// Plays a match to its end, sees that every machine plays the same one and
// loses nobody's turn, and that the host's recording plays it again, and tells
// its results.
wh::sim::RoundResults play_match(std::uint8_t sudden_death, std::uint32_t seed) {
    constexpr std::uint8_t TURN_SECONDS = 8;
    // How often each machine draws, how far its clock is ahead, and how long
    // its messages take to the host.
    constexpr std::array<std::uint64_t, PEERS> FRAME_EVERY_MS{7, 20, 33};
    constexpr std::array<std::uint64_t, PEERS> AHEAD_MS{0, 100'013, 377};
    constexpr std::array<std::uint64_t, PEERS - 1> DELAY_MS{60, 240};
    RoundsRig rig(PEERS, TURN_SECONDS, std::nullopt, true,
                  {.turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE,
                   .retreat_seconds = 3,
                   .round_seconds = ROUND_SECONDS,
                   .sudden_death = sudden_death,
                   .eventful = true,
                   .worms_animated = true});
    for (std::size_t wire = 0; wire < rig.wires.size(); ++wire) {
        rig.wires[wire].delay_ms = DELAY_MS.at(wire);
    }

    std::vector<RestlessPlayer> players;
    for (std::uint32_t slot = 0; slot < PEERS; ++slot) {
        rig.matches[slot]->set_backend(wh::game::DrawBackend::SDL);
        players.emplace_back(seed + slot);
    }

    std::vector<std::map<std::uint32_t, AtGate>> gates(PEERS);
    // The host's match at the gates and at its end.
    MatchTrace host;
    std::vector<Devices> devices(PEERS);
    constexpr std::uint64_t LONGEST_MS = std::uint64_t{20} * 60 * 1000;
    const auto ended = [&] {
        return std::ranges::all_of(rig.matches, [](const auto& match) { return match->end().has_value(); });
    };
    for (std::uint64_t ms = 0; ms < LONGEST_MS && !ended(); ++ms) {
        rig.pump(ms);
        for (std::size_t slot = 0; slot < PEERS; ++slot) {
            if (ms % FRAME_EVERY_MS.at(slot) != 0) {
                continue;
            }

            const std::uint64_t own_ms = ms + AHEAD_MS.at(slot);
            wh::game::Match& match = *rig.matches[slot];
            players[slot].play(own_ms, devices[slot]);
            rig.step(slot, own_ms, devices[slot]);
            const std::uint32_t round = MatchAccess::rounds(match).round_number();
            if (match.recording_stage() && !gates[slot].contains(round)) {
                gates[slot].emplace(round, AtGate{.steps = match.steps(), .checksum = match.checksum()});
                if (slot == 0) {
                    host.see(match);
                }
            }

            CHECK_FALSE(match.take_lost_turn());
            REQUIRE(MatchAccess::rounds(match).last_round_faults().empty());
            REQUIRE(MatchAccess::rounds(match).parted_peers().empty());
        }
    }

    for (const auto& match : rig.matches) {
        CHECK(match->end() == wh::game::MatchEnd::ROUND_ENDED);
        CHECK(match->steps() == rig.matches[0]->steps());
        CHECK(match->checksum() == rig.matches[0]->checksum());
    }

    for (std::size_t slot = 1; slot < PEERS; ++slot) {
        CAPTURE(slot);
        for (const auto& [round, gate] : gates[slot]) {
            CAPTURE(round);
            if (gates[0].contains(round)) {
                CHECK((gate == gates[0].at(round)));
            }
        }
    }

    host.see(*rig.matches[0]);
    const auto file = wh::game::testing::saved_recording(rig.game, *rig.matches[0]);
    CHECK(wh::game::testing::check_plays_back(rig.game, file, host) == host.last_frame());

    wh::sim::RoundResults results;
    for (std::size_t slot = 0; slot < PEERS; ++slot) {
        CAPTURE(slot);
        const auto over = rig.matches[slot]->finish_online(1);
        REQUIRE(over.has_value());
        REQUIRE(over.value().played.has_value());
        const wh::sim::RoundResults& own = over.value().played.value().results;
        if (slot == 0) {
            results = own;
        }

        CHECK(own == results);
    }

    return results;
}

}  // namespace

TEST_CASE("machines with clocks of their own and slow links play Immediate matches to their end", "[app]") {
    // A nuclear test, or everybody's health drops to one.
    constexpr std::uint8_t NUCLEAR_TEST = 1;
    constexpr std::uint8_t HEALTH_DROPS = 2;
    std::vector<wh::sim::RoundResults> matches;
    for (const std::uint32_t seed : {1'012'101U, 1'013'101U}) {
        for (const std::uint8_t sudden_death : {NUCLEAR_TEST, HEALTH_DROPS}) {
            CAPTURE(seed, sudden_death);
            matches.push_back(play_match(sudden_death, seed));
        }
    }

    // They were matches worth the name: every team shot, somebody took a crate
    // and it came to sudden death.
    const auto some_worm = [&](std::size_t team, const auto& did) {
        return std::ranges::any_of(
            matches, [&](const auto& match) { return std::ranges::any_of(match.teams.at(team).worms, did); });
    };
    bool crate_taken = false;
    for (std::size_t team = 0; team < PEERS; ++team) {
        CAPTURE(team);
        CHECK(some_worm(team, [](const auto& worm) { return worm.shots_fired > 1; }));
        CHECK(some_worm(team, [](const auto& worm) { return worm.turns_played > 1; }));
        crate_taken = crate_taken ||
                      some_worm(team, [](const auto& worm) { return worm.pickups_kind_1 + worm.pickups_kind_2 != 0; });
    }

    CHECK(crate_taken);
    constexpr std::uint32_t SECOND_MS = 1000;
    CHECK(std::ranges::any_of(matches,
                              [](const auto& match) { return match.match_time_ms > 2 * ROUND_SECONDS * SECOND_MS; }));
}
