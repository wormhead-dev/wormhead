// SPDX-License-Identifier: GPL-3.0-or-later
// A match of simultaneous turns played unseen, on a machine whose player looks
// at nothing: it is the very match the machines that show it play.
#include <rounds/restless_player.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>

#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace {

using wh::assets::WormheadTurnMode;
using wh::controls::Devices;
using wh::game::test::MatchAccess;
using wh::game::test::RestlessPlayer;
using wh::game::test::RoundsRig;

constexpr std::string_view GFX0 = "DATA\\Gfx\\Gfx0.dir";

}  // namespace

TEST_CASE("a match played unseen is the one that is shown, round by round to its end", "[game][online][simultaneous]") {
    constexpr std::size_t PEERS = 3;
    constexpr std::size_t SHOWN = 1;
    constexpr std::uint8_t TURN_SECONDS = 5;
    constexpr int MOST_FRAMES = 20'000;
    // A host nobody sees, and a player nobody sees.
    RoundsRig rig(
        PEERS, TURN_SECONDS, std::nullopt, true,
        {.round_seconds = std::uint8_t{25}, .eventful = true, .worms_animated = true, .unseen = {0, PEERS - 1}});
    std::vector<RestlessPlayer> players;
    players.reserve(PEERS);
    for (std::uint32_t slot = 0; slot < PEERS; ++slot) {
        players.emplace_back(wh::game::test::SEED + slot);
    }

    std::vector<Devices> devices(PEERS);
    // Each machine's checksum before the rounds it recorded a turn of.
    std::vector<std::map<std::uint32_t, std::uint32_t>> gates(PEERS);
    const auto ended = [&] {
        return std::ranges::all_of(rig.matches, [](const auto& match) { return match->end().has_value(); });
    };
    std::uint64_t now_ms = 0;
    for (int frame = 0; frame < MOST_FRAMES && !ended(); ++frame) {
        for (std::size_t slot = 0; slot < PEERS; ++slot) {
            players[slot].play(now_ms, devices[slot]);
        }

        rig.step_all(now_ms, devices);
        for (std::size_t slot = 0; slot < PEERS; ++slot) {
            wh::game::Match& match = *rig.matches[slot];
            REQUIRE(MatchAccess::rounds(match).last_round_faults().empty());
            REQUIRE_FALSE(match.take_lost_turn());
            if (match.recording_stage()) {
                gates[slot].try_emplace(MatchAccess::rounds(match).round_number(), match.checksum());
            }
        }
    }

    CHECK(gates[SHOWN].size() > 1);
    for (std::size_t slot = 0; slot < PEERS; ++slot) {
        CAPTURE(slot);
        CHECK(rig.matches[slot]->end() == wh::game::MatchEnd::ROUND_ENDED);
        CHECK(rig.matches[slot]->steps() == rig.matches[SHOWN]->steps());
        CHECK(rig.matches[slot]->checksum() == rig.matches[SHOWN]->checksum());
        for (const auto& [round, checksum] : gates[slot]) {
            CAPTURE(round);
            CHECK((!gates[SHOWN].contains(round) || gates[SHOWN].at(round) == checksum));
        }
    }
}

TEST_CASE("only a match of simultaneous turns is played unseen, and from its first step",
          "[game][online][simultaneous]") {
    SECTION("one whose turns come one after another is not") {
        RoundsRig rig(2, 1, std::nullopt, false, {.turn_mode = WormheadTurnMode::SEQUENTIAL});
        CHECK_FALSE(rig.matches[0]->play_unseen());
    }

    SECTION("one that is shown is not") {
        RoundsRig rig(2);
        CHECK_FALSE(rig.matches[0]->play_unseen());
    }

    SECTION("nor is one played unseen already") {
        RoundsRig rig(2, 1, std::nullopt, true, {.unseen = {0}});
        CHECK_FALSE(rig.matches[0]->play_unseen());
    }

    SECTION("nor is one whose weapon panel can't be measured") {
        RoundsRig rig(2, 1, std::nullopt, false);
        rig.game.write(GFX0, {});
        CHECK_FALSE(rig.matches[0]->play_unseen());
    }
}
