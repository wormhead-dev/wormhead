// SPDX-License-Identifier: GPL-3.0-or-later
// Online matches whose turns end at once, played by several machines through
// each match driving its own rounds with real keys: how long a turn lasts, what
// a late shot does, and what a slow, stopped or absent machine costs the others.

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/game/match/match.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/sim/match/round_results.hh>

#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <vector>

namespace {

using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::LostTurn;
using wh::game::TurnLoss;
using wh::game::test::FRAME_MS;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;

constexpr std::size_t FRAMES_A_SECOND = 50;
constexpr auto IMMEDIATE = wh::assets::WormheadTurnEndPolicy::IMMEDIATE;

// What a machine does before each of its frames of a round, by the frame's
// number.
using Player = std::function<void(std::size_t frame, Devices& devices)>;

void press(Devices& devices, Key key) { devices.apply(KeyEvent{.key = key, .down = true}); }

void release(Devices& devices, Key key) { devices.apply(KeyEvent{.key = key, .down = false}); }

// What each machine was seen to do in one round.
struct Seen {
    std::vector<std::size_t> recorded{};  // the most frames its recording had
    std::vector<bool> blast{};            // an explosion lit its play-out
    std::uint64_t took_ms = 0;
    std::uint32_t checksum = 0;
};

// Plays the round every machine is in to its end. `steps`, when given, says
// whether a machine runs at that time.
Seen play_round(RoundsRig& rig, std::uint64_t& now_ms, const std::vector<Player>& players,
                const std::function<bool(std::size_t slot, std::uint64_t into_ms)>& runs = {}) {
    constexpr std::uint64_t LONGEST_MS = 400'000;
    const std::size_t peers = rig.matches.size();
    const std::uint32_t round = MatchAccess::rounds(*rig.matches[0]).round_number();
    std::vector<Devices> devices(peers);
    std::vector<std::size_t> frames(peers, 0);
    Seen seen{.recorded = std::vector<std::size_t>(peers, 0), .blast = std::vector<bool>(peers, false)};
    const std::uint64_t start_ms = now_ms;
    for (auto& match : rig.matches) {
        REQUIRE(MatchAccess::rounds(*match).round_number() == round);
        match->set_backend(wh::game::DrawBackend::SDL);
    }

    const auto open = [&] {
        return std::ranges::any_of(
            rig.matches, [&](const auto& match) { return MatchAccess::rounds(*match).round_number() == round; });
    };
    while (open() && now_ms - start_ms < LONGEST_MS) {
        rig.pump(now_ms);
        for (std::size_t slot = 0; slot < peers; ++slot) {
            if (runs && !runs(slot, now_ms - start_ms)) {
                continue;
            }

            wh::game::Match& match = *rig.matches.at(slot);
            if (MatchAccess::rounds(match).round_number() == round && !MatchAccess::rounds(match).playing_out() &&
                slot < players.size() && players.at(slot)) {
                players.at(slot)(frames.at(slot)++, devices.at(slot));
            }

            rig.step(slot, now_ms, devices.at(slot));
            seen.recorded.at(slot) =
                std::max(seen.recorded.at(slot), MatchAccess::rounds(match).recording_stage_frames());
            if (MatchAccess::rounds(match).playing_out() && !match.frame().effects.lights.empty()) {
                seen.blast.at(slot) = true;
            }
        }

        rig.pump(now_ms);
        now_ms += FRAME_MS;
    }

    for (const auto& match : rig.matches) {
        REQUIRE(MatchAccess::rounds(*match).round_number() == round + 1);
        CHECK(MatchAccess::rounds(*match).last_round_faults().empty());
        CHECK(match->steps() == rig.matches[0]->steps());
        CHECK(match->checksum() == rig.matches[0]->checksum());
    }

    seen.took_ms = now_ms - start_ms;
    seen.checksum = rig.matches[0]->checksum();
    return seen;
}

Player holds(Key key, std::size_t from, std::size_t until) {
    return [=](std::size_t frame, Devices& devices) {
        if (frame == from) {
            press(devices, key);
        } else if (frame == until) {
            release(devices, key);
        }
    };
}

}  // namespace

TEST_CASE("an Immediate turn lasts as long as the scheme gives it, hot seat and retreat included", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 45;
    constexpr std::size_t HOT_SEAT = 5;
    constexpr std::size_t RETREAT = 3;
    RoundsRig rig(2, TURN_SECONDS, std::nullopt, true,
                  {.turn_end = IMMEDIATE, .hot_seat_seconds = HOT_SEAT, .retreat_seconds = RETREAT});
    std::uint64_t now_ms = 0;
    const Seen seen = play_round(rig, now_ms, {});
    // The round opens in the recording's first steps, and its last frames are
    // committed before they are seen here.
    constexpr std::size_t UNSEEN = 3;
    for (const std::size_t recorded : seen.recorded) {
        CHECK(recorded + UNSEEN >= (HOT_SEAT + TURN_SECONDS) * FRAMES_A_SECOND);
        CHECK(recorded <= (HOT_SEAT + TURN_SECONDS + RETREAT + 1) * FRAMES_A_SECOND);
    }
}

TEST_CASE("an Immediate shot still charging as the time runs out comes out", "[app]") {
    RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE, .retreat_seconds = 3});
    std::uint64_t now_ms = 0;
    // The time is up after 200 frames, with the shot held since frame 190.
    constexpr std::size_t PRESSED = 190;
    const Player shooter = [](std::size_t frame, Devices& devices) {
        if (frame == 1) {
            press(devices, Key::F1);
        } else if (frame == 2) {
            release(devices, Key::F1);
        } else if (frame == PRESSED) {
            press(devices, Key::SPACE);
        } else if (frame == PRESSED + 30) {
            release(devices, Key::SPACE);
        }
    };
    Seen first = play_round(rig, now_ms, {shooter});
    const Seen second = play_round(rig, now_ms, {});
    CHECK((first.blast[0] || second.blast[0]));
    CHECK((first.blast[1] || second.blast[1]));
}

TEST_CASE("an Immediate shot fired as the time runs out leaves the worm, whatever the weapon", "[app]") {
    // Some charge, some wind up and fire in bursts, some are dropped.
    const Key weapon = GENERATE(Key::F1, Key::F2, Key::F3, Key::F5);
    CAPTURE(weapon);
    // The match ends with its first turn, and its statistics count the shots.
    RoundsRig rig(
        2, 4, std::nullopt, true,
        {.turn_end = IMMEDIATE, .retreat_seconds = 3, .round_seconds = std::uint8_t{1}, .worms_animated = true});
    // The time is up after 200 frames.
    constexpr std::size_t FIRES_AT = 196;
    constexpr std::uint64_t LONGEST_MS = 60'000;
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    for (std::size_t frame = 0; now_ms < LONGEST_MS && !(rig.matches[0]->end() && rig.matches[1]->end()); ++frame) {
        holds(weapon, 1, 3)(frame, devices[0]);
        holds(Key::SPACE, FIRES_AT, FIRES_AT + 40)(frame, devices[0]);
        rig.step_all(now_ms, devices);
    }

    for (const auto& match : rig.matches) {
        REQUIRE(match->end() == wh::game::MatchEnd::ROUND_ENDED);
        const auto over = match->finish_online(1);
        REQUIRE(over.has_value());
        REQUIRE(over.value().played.has_value());
        CHECK(std::ranges::any_of(over.value().played.value().results.teams.at(0).worms,
                                  [](const auto& worm) { return worm.shots_fired == 1; }));
    }
}

TEST_CASE("a machine that reaches its Immediate turn late keeps the whole of it", "[app]") {
    constexpr std::uint64_t LATE_MS = 3000;
    const auto play = [](bool moves) {
        RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
        std::uint64_t now_ms = 0;
        return play_round(rig, now_ms, {{}, moves ? holds(Key::LEFT, 150, 190) : Player{}},
                          [](std::size_t slot, std::uint64_t into_ms) { return slot == 0 || into_ms >= LATE_MS; })
            .checksum;
    };
    CHECK(play(true) != play(false));
}

TEST_CASE("a machine that stops for several seconds in its Immediate turn loses none of it", "[app]") {
    const auto play = [](bool moves) {
        RoundsRig rig(2, 6, std::nullopt, true, {.turn_end = IMMEDIATE});
        std::uint64_t now_ms = 0;
        // Its frames 100 on come after the stop.
        return play_round(rig, now_ms, {{}, moves ? holds(Key::LEFT, 200, 240) : Player{}},
                          [](std::size_t slot, std::uint64_t into_ms) {
                              return slot == 0 || into_ms < 2000 || into_ms >= 7000;
                          })
            .checksum;
    };
    CHECK(play(true) != play(false));
}

TEST_CASE("a machine that stops for longer in its Immediate turn loses none of it either", "[app]") {
    constexpr std::uint64_t STOPS_AT_MS = 2000;
    constexpr std::uint64_t STOPPED_MS = 13'000;
    const auto play = [](bool before, bool after) {
        RoundsRig rig(2, 6, std::nullopt, true, {.turn_end = IMMEDIATE});
        std::uint64_t now_ms = 0;
        // Its frames 100 on come after the stop.
        const Player player = [=](std::size_t frame, Devices& devices) {
            if (before) {
                holds(Key::LEFT, 20, 60)(frame, devices);
            }
            if (after) {
                holds(Key::RIGHT, 200, 240)(frame, devices);
            }
        };
        return play_round(rig, now_ms, {{}, player},
                          [](std::size_t slot, std::uint64_t into_ms) {
                              return slot == 0 || into_ms < STOPS_AT_MS || into_ms >= STOPS_AT_MS + STOPPED_MS;
                          })
            .checksum;
    };
    const std::uint32_t still = play(false, false);
    const std::uint32_t before = play(true, false);
    CHECK(before != still);
    CHECK(play(false, true) != still);
    CHECK(play(true, true) != before);
}

TEST_CASE("a machine that stops while a round plays out has the whole of its next Immediate turn", "[app]") {
    constexpr std::uint64_t STOPPED_MS = 13'000;
    constexpr std::uint64_t LONGEST_MS = 120'000;
    const auto play = [](bool moves) {
        RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
        std::uint64_t now_ms = 0;
        std::vector<Devices> devices(2);
        std::optional<std::uint64_t> stopped_at;
        std::size_t frame = 0;
        while (now_ms < LONGEST_MS && (MatchAccess::rounds(*rig.matches[0]).round_number() < 2 ||
                                       MatchAccess::rounds(*rig.matches[1]).round_number() < 2)) {
            const wh::game::Match& late = *rig.matches[1];
            if (!stopped_at && MatchAccess::rounds(late).playing_out()) {
                stopped_at = now_ms;
            }

            rig.pump(now_ms);
            rig.step(0, now_ms, devices[0]);
            if (!stopped_at || now_ms >= *stopped_at + STOPPED_MS) {
                if (moves && MatchAccess::rounds(late).round_number() == 1 &&
                    !MatchAccess::rounds(late).playing_out()) {
                    holds(Key::LEFT, 150, 190)(frame++, devices[1]);
                }

                rig.step(1, now_ms, devices[1]);
            }

            rig.pump(now_ms);
            now_ms += FRAME_MS;
        }

        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 2);
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 2);
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        return rig.matches[0]->checksum();
    };
    CHECK(play(true) != play(false));
}

TEST_CASE("a player whose machine stopped for too long is told that the turn was left out", "[app]") {
    RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    static_cast<void>(play_round(rig, now_ms, {}, [](std::size_t slot, std::uint64_t into_ms) {
        return slot == 0 || into_ms < 2000 || into_ms >= 35'000;
    }));
    CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
    CHECK_FALSE(rig.matches[0]->take_lost_turn());
    CHECK(rig.matches[1]->take_lost_turn() == LostTurn{.loss = TurnLoss::LEFT_OUT});
    CHECK_FALSE(rig.matches[1]->take_lost_turn());

    // Its next turn counts again.
    static_cast<void>(play_round(rig, now_ms, {}));
    CHECK_FALSE(rig.matches[1]->take_lost_turn());
}

TEST_CASE("a player whose recording could not be sent is told, and nobody waits for it", "[app]") {
    RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(2);
    while (now_ms < 2000) {
        rig.step_all(now_ms, devices);
    }

    // The round has the player's turn already, so the recording is refused.
    REQUIRE(rig.matches[1]->recording_stage());
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round({.team = 2, .frames = {}}).has_value());
    static_cast<void>(play_round(rig, now_ms, {}));
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
    CHECK_FALSE(rig.matches[0]->take_lost_turn());
    CHECK(rig.matches[1]->take_lost_turn() == LostTurn{.loss = TurnLoss::NOT_SENT});
    CHECK_FALSE(rig.matches[1]->take_lost_turn());
}

TEST_CASE("a player of two teams plays the first of them in every Immediate turn", "[app]") {
    // The team whose number comes up first changes from turn to turn.
    constexpr std::uint32_t ROUNDS = 4;
    const auto play = [](std::uint32_t moves_in) {
        RoundsRig rig(2, 3, std::size_t{3}, true, {.turn_end = IMMEDIATE, .owners = {0, 1, 0}});
        std::uint64_t now_ms = 0;
        std::uint32_t checksum = 0;
        for (std::uint32_t round = 0; round < ROUNDS; ++round) {
            checksum = play_round(rig, now_ms, {round == moves_in ? holds(Key::LEFT, 10, 80) : Player{}}).checksum;
        }

        return checksum;
    };
    const std::uint32_t still = play(ROUNDS);
    for (std::uint32_t round = 0; round < ROUNDS; ++round) {
        CAPTURE(round);
        CHECK(play(round) != still);
    }
}

TEST_CASE("an Immediate round is over as soon as every player has finished", "[app]") {
    RoundsRig rig(2, 45, std::nullopt, true, {.turn_end = IMMEDIATE, .retreat_seconds = 3});
    std::uint64_t now_ms = 0;
    const Player shooter = [](std::size_t frame, Devices& devices) {
        if (frame == 1) {
            press(devices, Key::F1);
        } else if (frame == 2) {
            release(devices, Key::F1);
        } else if (frame == 10) {
            press(devices, Key::SPACE);
        } else if (frame == 20) {
            release(devices, Key::SPACE);
        }
    };
    const Seen seen = play_round(rig, now_ms, {shooter, shooter});
    CHECK(seen.took_ms < 15'000);
    CHECK(seen.recorded[0] < 8 * FRAMES_A_SECOND);
}

TEST_CASE("the recording's countdown never says that nothing is left of a turn that goes on", "[app]") {
    const Key weapon = GENERATE(Key::F1, Key::F2, Key::F5);
    CAPTURE(weapon);
    RoundsRig rig(2, 45, std::nullopt, true, {.turn_end = IMMEDIATE, .retreat_seconds = 3, .worms_animated = true});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(2);
    std::vector<std::optional<std::uint64_t>> shown;
    constexpr std::size_t LONGEST = 20 * FRAMES_A_SECOND;
    for (std::size_t frame = 0; frame < LONGEST && (frame < 2 || rig.matches[0]->recording_stage()); ++frame) {
        holds(weapon, 3, 6)(frame, devices[0]);
        holds(Key::SPACE, 10, 20)(frame, devices[0]);
        rig.step_all(now_ms, devices);
        if (rig.matches[0]->recording_stage()) {
            shown.push_back(rig.matches[0]->recording_left_ms());
        }
    }

    CHECK(shown.size() < LONGEST);
    CHECK(std::ranges::count(shown, std::optional<std::uint64_t>{std::uint64_t{0}}) == 0);
}

TEST_CASE("a player who finishes an Immediate turn early waits for the one who plays on", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 20;
    const auto play = [](bool moves_late) {
        RoundsRig rig(2, TURN_SECONDS, std::nullopt, true, {.turn_end = IMMEDIATE, .retreat_seconds = 3});
        std::uint64_t now_ms = 0;
        const Player shooter = [](std::size_t frame, Devices& devices) {
            if (frame == 1) {
                press(devices, Key::F1);
            } else if (frame == 2) {
                release(devices, Key::F1);
            } else if (frame == 10) {
                press(devices, Key::SPACE);
            } else if (frame == 20) {
                release(devices, Key::SPACE);
            }
        };
        // Aiming, since a walk may end in a fall and the turn with it.
        const Player aimer = [moves_late](std::size_t frame, Devices& devices) {
            holds(Key::UP, 5, 10)(frame, devices);
            if (moves_late) {
                holds(Key::DOWN, 900, 930)(frame, devices);
            }
        };
        return play_round(rig, now_ms, {shooter, aimer});
    };
    const Seen seen = play(true);
    CHECK(seen.recorded[0] < 8 * FRAMES_A_SECOND);
    CHECK(seen.recorded[1] >= 19 * FRAMES_A_SECOND);
    CHECK(seen.checksum != play(false).checksum);
}

TEST_CASE("a machine that stops for good in an Immediate turn does not hold up the others", "[app]") {
    RoundsRig rig(3, 6, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(3);
    constexpr std::uint64_t STOPS_AT_MS = 2000;
    // Its turn, the time it is waited for, and the play-out.
    constexpr std::uint64_t LONGEST_MS = 60'000;
    while (now_ms < LONGEST_MS && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                   MatchAccess::rounds(*rig.matches[2]).round_number() == 0)) {
        rig.pump(now_ms);
        rig.step(0, now_ms, devices[0]);
        if (now_ms < STOPS_AT_MS) {
            rig.step(1, now_ms, devices[1]);
        }
        rig.step(2, now_ms, devices[2]);
        rig.pump(now_ms);
        now_ms += FRAME_MS;
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
}

TEST_CASE("a machine that stays stopped is waited for once, and plays again as it comes back", "[app]") {
    RoundsRig rig(3, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(3);
    constexpr std::uint64_t STOPS_AT_MS = 2000;
    constexpr std::uint64_t LONGEST_MS = 200'000;
    constexpr std::uint32_t STOPPED_ROUNDS = 3;
    const auto step = [&](bool stopped) {
        rig.pump(now_ms);
        for (const std::size_t slot : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
            if (slot != 1 || !stopped) {
                rig.step(slot, now_ms, devices[slot]);
            }
        }
        rig.pump(now_ms);
        now_ms += FRAME_MS;
    };
    std::vector<std::uint64_t> took_ms;
    for (std::uint32_t round = 0; round < STOPPED_ROUNDS; ++round) {
        const std::uint64_t start_ms = now_ms;
        while (now_ms < LONGEST_MS && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                       MatchAccess::rounds(*rig.matches[2]).round_number() == round)) {
            step(now_ms >= STOPS_AT_MS);
        }

        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == round + 1);
        REQUIRE(MatchAccess::rounds(*rig.matches[2]).round_number() == round + 1);
        took_ms.push_back(now_ms - start_ms);
    }

    // A turn of four seconds and its play-out, and the wait only once.
    constexpr std::uint64_t WITHOUT_WAIT_MS = 15'000;
    CHECK(took_ms.at(0) >= 30'000);
    CHECK(took_ms.at(1) <= WITHOUT_WAIT_MS);
    CHECK(took_ms.at(2) <= WITHOUT_WAIT_MS);

    // Back again, it sees what it missed, and its next turn counts.
    const auto behind = [&] {
        return std::ranges::any_of(rig.matches, [](const auto& match) {
            return MatchAccess::rounds(*match).round_number() <= STOPPED_ROUNDS;
        });
    };
    while (now_ms < LONGEST_MS && behind()) {
        step(false);
    }

    for (const auto& match : rig.matches) {
        CHECK(MatchAccess::rounds(*match).round_number() == STOPPED_ROUNDS + 1);
        CHECK(MatchAccess::rounds(*match).last_round_faults().empty());
        CHECK_FALSE(MatchAccess::rounds(*match).last_round_left_out());
        CHECK(match->checksum() == rig.matches[0]->checksum());
    }
}

TEST_CASE("a host that stops for good ends the Immediate match for the others", "[app]") {
    RoundsRig rig(2, 6, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(2);
    constexpr std::uint64_t STOPS_AT_MS = 2000;
    constexpr std::uint64_t LONGEST_MS = 150'000;
    while (now_ms < LONGEST_MS && !rig.matches[1]->end()) {
        rig.pump(now_ms);
        if (now_ms < STOPS_AT_MS) {
            rig.step(0, now_ms, devices[0]);
        }
        rig.step(1, now_ms, devices[1]);
        rig.pump(now_ms);
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[1]->end() == wh::game::MatchEnd::HOST_LOST);
}

TEST_CASE("a minimised machine keeps to the Immediate rounds of the others", "[app]") {
    RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(2);
    const auto play_until = [&](std::uint32_t round, std::uint64_t within_ms) {
        const std::uint64_t until = now_ms + within_ms;
        while (now_ms < until && (MatchAccess::rounds(*rig.matches[0]).round_number() < round ||
                                  MatchAccess::rounds(*rig.matches[1]).round_number() < round)) {
            rig.step_all(now_ms, devices);
        }
    };
    constexpr std::uint64_t SECOND_MS = 1000;
    play_until(1, SECOND_MS);
    REQUIRE(rig.matches[1]->recording_stage());
    rig.matches[1]->set_minimized(true, devices[1]);
    constexpr std::uint64_t WAITED_MS = 60 * SECOND_MS;
    play_until(1, WAITED_MS);
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());

    rig.matches[1]->set_minimized(false, devices[1]);
    play_until(2, WAITED_MS);
    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 2);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 2);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("a player whose window was minimised for too long is told that the turn ended early", "[app]") {
    // The host's machine or another.
    const std::size_t slot = GENERATE(std::size_t{0}, std::size_t{1});
    CAPTURE(slot);
    constexpr std::uint64_t MINIMISED_AT_MS = 1000;
    const auto play = [slot](std::uint64_t minimised_ms) {
        RoundsRig rig(2, 4, std::nullopt, true, {.turn_end = IMMEDIATE});
        std::uint64_t now_ms = 0;
        std::vector<Devices> devices(2);
        while (now_ms < MINIMISED_AT_MS) {
            rig.step_all(now_ms, devices);
        }

        rig.matches[slot]->set_minimized(true, devices[slot]);
        while (now_ms < MINIMISED_AT_MS + minimised_ms) {
            rig.step_all(now_ms, devices);
        }

        rig.matches[slot]->set_minimized(false, devices[slot]);
        static_cast<void>(play_round(rig, now_ms, {}));
        CHECK_FALSE(rig.matches[1 - slot]->take_lost_turn());
        const std::optional<LostTurn> told = rig.matches[slot]->take_lost_turn();
        CHECK_FALSE(rig.matches[slot]->take_lost_turn());
        return told;
    };
    constexpr std::uint64_t WAITED_FOR_MS = 8000;
    constexpr std::uint64_t TOO_LONG_MS = 12'000;
    CHECK_FALSE(play(WAITED_FOR_MS));
    CHECK(play(TOO_LONG_MS) == LostTurn{.loss = TurnLoss::MINIMISED});
}

TEST_CASE("a player whose machine is too slow for the round is told that the turn ended early", "[app]") {
    RoundsRig rig(2, 8, std::nullopt, true, {.turn_end = IMMEDIATE});
    std::uint64_t now_ms = 0;
    // It plays a few frames every five seconds, until the host has told it
    // that the round's time is over.
    constexpr std::uint64_t EVERY_MS = 5000;
    constexpr std::uint64_t PLAYS_FOR_MS = 3 * FRAME_MS;
    constexpr std::uint64_t TOLD_BY_MS = 110'000;
    static_cast<void>(play_round(rig, now_ms, {}, [](std::size_t slot, std::uint64_t into_ms) {
        return slot == 0 || into_ms % EVERY_MS < PLAYS_FOR_MS || into_ms >= TOLD_BY_MS;
    }));
    CHECK_FALSE(rig.matches[0]->take_lost_turn());
    CHECK(rig.matches[1]->take_lost_turn() == LostTurn{.loss = TurnLoss::TIME_OVER});
    CHECK_FALSE(rig.matches[1]->take_lost_turn());
}

TEST_CASE("machines whose Immediate matches differ are told so once", "[app]") {
    RoundsRig rig(2, 2, std::nullopt, true, {.turn_end = IMMEDIATE, .other_seed_slot = std::uint8_t{1}});
    REQUIRE(rig.matches[0]->checksum() != rig.matches[1]->checksum());
    std::uint64_t now_ms = 0;
    std::vector<Devices> devices(2);
    std::vector<std::vector<std::uint8_t>> told(2);
    constexpr std::uint64_t LONGEST_MS = 60'000;
    while (now_ms < LONGEST_MS && (MatchAccess::rounds(*rig.matches[0]).round_number() < 2 ||
                                   MatchAccess::rounds(*rig.matches[1]).round_number() < 2)) {
        rig.step_all(now_ms, devices);
        for (std::size_t slot = 0; slot < told.size(); ++slot) {
            std::ranges::copy(rig.matches[slot]->take_parted_peers(), std::back_inserter(told[slot]));
        }
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 2);
    CHECK(told[0] == std::vector<std::uint8_t>{1});
    CHECK(told[1] == std::vector<std::uint8_t>{0});
}

TEST_CASE("an online match of turns in sequence that end at once plays alike on every machine", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 6;
    constexpr std::uint8_t ROUND_SECONDS = 60;
    constexpr std::uint64_t DELAY_MS = 60;
    constexpr std::size_t PEERS = 3;
    RoundsRig rig(PEERS, TURN_SECONDS, std::nullopt, true,
                  {.turn_end = IMMEDIATE,
                   .retreat_seconds = 3,
                   .turn_mode = wh::assets::WormheadTurnMode::SEQUENTIAL,
                   .round_seconds = ROUND_SECONDS,
                   .worms_animated = true});
    for (auto& wire : rig.wires) {
        wire.delay_ms = DELAY_MS;
    }

    for (const auto& match : rig.matches) {
        REQUIRE_FALSE(match->simultaneous());
    }

    // Every machine fires all the time: its keys count in its own turns. An
    // online match starts with its chat line open, which Page Up closes.
    const Player shooter = [](std::size_t frame, Devices& devices) {
        constexpr std::size_t CLOSES_CHAT_AT = 5;
        holds(Key::PAGE_UP, CLOSES_CHAT_AT, CLOSES_CHAT_AT + 2)(frame, devices);
        constexpr std::size_t PERIOD = 100;
        const std::size_t at = frame % PERIOD;
        if (at == 2) {
            press(devices, Key::F1);
        } else if (at == 4) {
            release(devices, Key::F1);
        } else if (at == 10) {
            press(devices, Key::SPACE);
        } else if (at == 40) {
            release(devices, Key::SPACE);
        }
    };
    constexpr std::size_t COMPARED_EVERY = 10;
    constexpr std::uint64_t LONGEST_MS = 300'000;
    std::vector<Devices> devices(PEERS);
    std::vector<std::map<std::size_t, std::uint32_t>> states(PEERS);
    std::uint64_t now_ms = 0;
    std::size_t frame = 0;
    const auto ended = [&] {
        return std::ranges::all_of(rig.matches, [](const auto& match) { return match->end().has_value(); });
    };
    while (now_ms < LONGEST_MS && !ended()) {
        for (Devices& device : devices) {
            shooter(frame, device);
        }

        ++frame;
        rig.step_all(now_ms, devices);
        for (std::size_t slot = 0; slot < PEERS; ++slot) {
            if (rig.matches[slot]->steps() % COMPARED_EVERY == 0) {
                states[slot].try_emplace(rig.matches[slot]->steps(), rig.matches[slot]->checksum());
            }
        }
    }

    for (const auto& match : rig.matches) {
        CHECK(match->end() == wh::game::MatchEnd::ROUND_ENDED);
    }

    for (std::size_t slot = 1; slot < PEERS; ++slot) {
        std::size_t compared = 0;
        for (const auto& [step, checksum] : states[slot]) {
            if (const auto host = states[0].find(step); host != states[0].end()) {
                CAPTURE(slot, step);
                CHECK(host->second == checksum);
                ++compared;
            }
        }

        CHECK(compared >= rig.matches[0]->steps() / COMPARED_EVERY / 2);
    }

    // Every player had turns, and shot in them, and the machines tell the same
    // of the round. How long each waited for the others at its end is its own.
    std::vector<wh::sim::RoundResults> results;
    for (const auto& match : rig.matches) {
        const auto over = match->finish_online(1);
        REQUIRE(over.has_value());
        REQUIRE(over.value().played.has_value());
        results.push_back(over.value().played.value().results);
        results.back().match_time_ms = 0;
        CHECK(results.back() == results.front());
    }

    for (std::size_t team = 0; team < PEERS; ++team) {
        CAPTURE(team);
        const auto& worms = results[0].teams.at(team).worms;
        CHECK(std::ranges::any_of(worms, [](const auto& worm) { return worm.shots_fired != 0; }));
        CHECK(std::ranges::any_of(worms, [](const auto& worm) { return worm.turns_played > 1; }));
    }
}
