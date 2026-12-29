// SPDX-License-Identifier: GPL-3.0-or-later
// Whole matches of online Immediate rounds as they are really played: every
// machine has a clock and a frame rate of its own, the links are slow, and the
// players do a bit of everything until somebody has won.

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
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
#include <random>
#include <vector>

namespace {

using wh::controls::Devices;
using wh::controls::Key;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;

// A player who picks weapons, aims, walks, jumps, points and fires as it comes.
class RestlessPlayer {
public:
    explicit RestlessPlayer(std::uint32_t seed) : chance_(seed) {}

    // What they do at `ms` of their machine's time.
    void play(std::uint64_t ms, Devices& devices) {
        if (ms < next_ms_) {
            return;
        }

        if (held_) {
            devices.apply(wh::controls::KeyEvent{.key = *held_, .down = false});
            held_.reset();
            next_ms_ = ms + pick(20, 200);
            return;
        }

        constexpr std::array KEYS{Key::F1,    Key::F2,    Key::F3,     Key::F4,        Key::F5,
                                  Key::F6,    Key::F7,    Key::F8,     Key::LEFT,      Key::RIGHT,
                                  Key::UP,    Key::DOWN,  Key::SPACE,  Key::SPACE,     Key::LEFT,
                                  Key::RIGHT, Key::SPACE, Key::RETURN, Key::BACKSPACE, Key::SPACE};
        constexpr std::uint32_t CLICKS = 2;
        const std::uint32_t what = pick(0, KEYS.size() + CLICKS);
        if (what < KEYS.size()) {
            held_ = KEYS.at(what);
            devices.apply(wh::controls::KeyEvent{.key = *held_, .down = true});
        } else {
            constexpr std::int32_t FAR = 200;
            constexpr std::size_t SPAN = std::size_t{2} * std::size_t{FAR};
            devices.apply(wh::controls::PointerMotion{.dx = static_cast<std::int32_t>(pick(0, SPAN)) - FAR,
                                                      .dy = static_cast<std::int32_t>(pick(0, SPAN)) - FAR});
            devices.apply(
                wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = !pressed_});
            pressed_ = !pressed_;
        }

        next_ms_ = ms + pick(40, 400);
    }

private:
    std::uint32_t pick(std::uint32_t from, std::size_t until) {
        return from + static_cast<std::uint32_t>(chance_() % (until - from));
    }

    std::minstd_rand chance_;
    std::uint64_t next_ms_ = 0;
    std::optional<Key> held_;
    bool pressed_ = false;
};

// A machine's match before one of the rounds.
struct AtGate {
    std::size_t steps = 0;
    std::uint32_t checksum = 0;

    friend bool operator==(const AtGate&, const AtGate&) = default;
};

constexpr std::size_t PEERS = 3;
constexpr std::uint8_t ROUND_SECONDS = 25;

// Plays a match to its end, sees that every machine plays the same one and
// loses nobody's turn, and tells its results.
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
            if (match.recording_stage()) {
                gates[slot].try_emplace(MatchAccess::rounds(match).round_number(),
                                        AtGate{.steps = match.steps(), .checksum = match.checksum()});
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
