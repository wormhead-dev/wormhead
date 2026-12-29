// SPDX-License-Identifier: GPL-3.0-or-later
// A simultaneous online match drives its own rounds: whole matches of several
// machines in one process, each advanced frame by frame as the app does.
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>

#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

namespace session = wh::protocol::session;

using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::test::FRAME_MS;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;
using wh::game::test::RoundsRules;

constexpr std::uint64_t MINUTE_MS = 60'000;

// Rounds that end their turns so, with worms that get up after a fall, so that
// each play-out settles.
RoundsRules ending(wh::assets::WormheadTurnEndPolicy turn_end) {
    RoundsRules rules;
    rules.turn_end = turn_end;
    rules.worms_animated = true;
    return rules;
}

// Everybody plays, a key held so that each has a turn to play out, until the
// first round's play-out runs on every machine.
void play_to_the_play_out(RoundsRig& rig, std::uint64_t& now_ms, std::vector<Devices>& devices) {
    constexpr int MOST_TICKS = 3000;
    for (Devices& keys : devices) {
        keys.apply(KeyEvent{.key = Key::LEFT, .down = true});
    }

    const auto playing_out = [](const auto& match) { return MatchAccess::rounds(*match).playing_out(); };
    for (int tick = 0; tick < MOST_TICKS && !std::ranges::all_of(rig.matches, playing_out); ++tick) {
        rig.step_all(now_ms, devices);
    }

    REQUIRE(std::ranges::all_of(rig.matches, playing_out));
}

}  // namespace

TEST_CASE("a simultaneous online match drives two rounds, each as long as the scheme's turn", "[app]") {
    RoundsRig rig(2, 1);
    REQUIRE(rig.matches[0]->online_host());
    CHECK_FALSE(rig.matches[1]->online_host());
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_local_team() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).online_local_team() == 2);
    CHECK(MatchAccess::rounds(*rig.matches[0]).max_round_frames() == 50);

    const std::uint32_t start_checksum = rig.matches[0]->checksum();
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 100;

    for (std::uint32_t round = 0; round < 2; ++round) {
        devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = true});
        devices[1].apply(KeyEvent{.key = round == 0 ? Key::RIGHT : Key::LEFT, .down = true});

        rig.step_all(now_ms, devices);
        CHECK(rig.matches[0]->recording_stage());
        CHECK(rig.matches[1]->recording_stage());
        CHECK_FALSE(rig.matches[0]->waiting_for_others());
        // The clock is the recording's own: a frame recorded is a frame gone.
        const auto remaining = rig.matches[0]->recording_left_ms();
        REQUIRE(remaining.has_value());
        CHECK(remaining.value() + (MatchAccess::rounds(*rig.matches[0]).recording_stage_frames() * FRAME_MS) ==
              std::uint64_t{1000});

        for (int tick = 0; tick < 500 && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                          MatchAccess::rounds(*rig.matches[1]).round_number() == round);
             ++tick) {
            if (tick == 20) {
                devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = false});
                devices[1].apply(KeyEvent{.key = round == 0 ? Key::RIGHT : Key::LEFT, .down = false});
            }
            rig.step_all(now_ms, devices);
        }

        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == round + 1);
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == round + 1);
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
        CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
        CHECK_FALSE(rig.matches[0]->waiting_for_others());
        CHECK_FALSE(rig.matches[1]->waiting_for_others());
    }

    CHECK(rig.matches[0]->checksum() != start_checksum);

    // Confirm the client's recorded movement changed the play-out outcome
    // relative to an identical baseline where only the host holds keys.
    RoundsRig host_only(2, 1);
    std::vector<Devices> host_only_devices(2);
    std::uint64_t baseline_ms = 100;
    for (std::uint32_t round = 0; round < 2; ++round) {
        host_only_devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = true});
        host_only.step_all(baseline_ms, host_only_devices);
        for (int tick = 0; tick < 500 && (MatchAccess::rounds(*host_only.matches[0]).round_number() == round ||
                                          MatchAccess::rounds(*host_only.matches[1]).round_number() == round);
             ++tick) {
            if (tick == 20) {
                host_only_devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = false});
            }
            host_only.step_all(baseline_ms, host_only_devices);
        }
        REQUIRE(MatchAccess::rounds(*host_only.matches[0]).round_number() == round + 1);
        REQUIRE(MatchAccess::rounds(*host_only.matches[1]).round_number() == round + 1);
    }
    CHECK(rig.matches[0]->checksum() != host_only.matches[0]->checksum());
}

TEST_CASE("a simultaneous online match waits for a client that starts late so its input plays out", "[app]") {
    constexpr std::uint64_t ONE_WAY_DELAY_MS = 120;
    constexpr std::uint64_t CLIENT_START_LAG_MS = 120;

    const auto run_delayed = [&](bool client_moves) -> std::uint32_t {
        RoundsRig rig(2, 1);
        std::vector<Devices> devices(2);
        std::uint64_t now_ms = 0;

        // Play round 0 first so the opening settle finishes and both teams
        // hold active turns going into round 1.
        for (int tick = 0; tick < 600 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                          MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
             ++tick) {
            rig.step_all(now_ms, devices);
        }
        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);

        // Enable network latency and start the client late for round 1.
        rig.wires[0].delay_ms = ONE_WAY_DELAY_MS;
        const std::uint64_t round1_host_start_ms = now_ms;
        if (client_moves) {
            devices[1].apply(KeyEvent{.key = Key::LEFT, .down = true});
        }

        bool saw_open_past_host_turn = false;
        bool saw_revealing = false;
        for (int tick = 0; tick < 600 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 1 ||
                                          MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
             ++tick) {
            rig.pump(now_ms);
            rig.step(0, now_ms, devices[0]);
            if (now_ms >= round1_host_start_ms + CLIENT_START_LAG_MS) {
                rig.step(1, now_ms, devices[1]);
            }
            rig.pump(now_ms);
            if (now_ms >= round1_host_start_ms + 1000 &&
                MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING) {
                saw_open_past_host_turn = true;
            }
            if (MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING) {
                saw_revealing = true;
            }
            now_ms += FRAME_MS;
        }

        REQUIRE(saw_open_past_host_turn);
        REQUIRE(saw_revealing);
        REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 2);
        REQUIRE(MatchAccess::rounds(*rig.matches[1]).round_number() == 2);
        CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
        CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        return rig.matches[0]->checksum();
    };

    const std::uint32_t idle_checksum = run_delayed(false);
    const std::uint32_t moved_checksum = run_delayed(true);
    CHECK(moved_checksum != idle_checksum);
}

TEST_CASE("a simultaneous online match goes on without a client that has stopped", "[app]") {
    constexpr std::uint64_t STOPS_MS = 2000;
    constexpr std::uint64_t WAITED_MS = 10'000;
    constexpr std::uint64_t GRACE_MS = 20'000;
    RoundsRig rig(2, 4);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    while (now_ms < STOPS_MS) {
        rig.step_all(now_ms, devices);
    }

    REQUIRE(rig.matches[1]->recording_stage());
    while (now_ms < WAITED_MS + GRACE_MS) {
        rig.step(0, now_ms, devices[0]);
        rig.pump();
        CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING);
        now_ms += FRAME_MS;
    }

    while (now_ms < STOPS_MS + WAITED_MS + GRACE_MS + 1000 &&
           MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING) {
        rig.step(0, now_ms, devices[0]);
        rig.pump();
        now_ms += FRAME_MS;
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() != session::RoundPhase::COMMITTING);
    // Client resumes and receives the completed round while still recording.
    for (int tick = 0; tick < 1000 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                       MatchAccess::rounds(*rig.matches[1]).round_number() == 0);
         ++tick) {
        rig.step_all(now_ms, devices);
    }

    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("a simultaneous online match sends a Settle surrender's recording early and plays the round out", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 20;
    constexpr std::uint64_t TURN_MS = std::uint64_t{TURN_SECONDS} * 1000;
    constexpr std::uint64_t SURRENDERS_MS = 6200;
    constexpr int MOST_TICKS = 4000;
    RoundsRig rig(2, TURN_SECONDS);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    std::optional<std::uint64_t> sent_ms;
    for (int tick = 0; tick < MOST_TICKS && !(rig.matches[0]->end() && rig.matches[1]->end()); ++tick) {
        // Select Surrender after Skip Go, then use it.
        devices[0].apply(KeyEvent{.key = Key::F12, .down = now_ms == 6000 || now_ms == 6100});
        devices[0].apply(KeyEvent{.key = Key::SPACE, .down = now_ms == SURRENDERS_MS});
        rig.step_all(now_ms, devices);
        if (!sent_ms && MatchAccess::rounds(*rig.matches[0]).online_round_submitted()) {
            sent_ms = now_ms;
        }
    }

    // The recording went once the player's own match had stopped, before
    // the turn's time. The other player's turn was recorded to its end.
    REQUIRE(sent_ms.has_value());
    CHECK(sent_ms.value() > SURRENDERS_MS);
    CHECK(sent_ms.value() < TURN_MS);
    CHECK(now_ms > TURN_MS);
    // The surrender ended the match on both machines alike.
    CHECK(rig.matches[0]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(rig.matches[1]->end() == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(MatchAccess::rounds(*rig.matches[0]).last_round_faults().empty());
    CHECK(MatchAccess::rounds(*rig.matches[1]).last_round_faults().empty());
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("a simultaneous online match gives each placement ten seconds and combat the scheme's turn", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 2;
    constexpr std::uint64_t COMBAT_MS = 2000;
    constexpr std::uint64_t PLACEMENT_MS = 10000;
    constexpr std::size_t COMBAT_FRAMES = 100;
    constexpr std::size_t PLACEMENT_FRAMES = 500;
    constexpr std::uint32_t PLACEMENTS = 4;
    RoundsRig rig(2, TURN_SECONDS, std::nullopt, true,
                  {.turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE, .place_by_hand = true});
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;

    const auto finish_round = [&](std::uint32_t round) {
        for (std::size_t tick = 0;
             tick < 3 * PLACEMENT_FRAMES && (MatchAccess::rounds(*rig.matches[0]).round_number() == round ||
                                             MatchAccess::rounds(*rig.matches[1]).round_number() == round);
             ++tick) {
            rig.step_all(now_ms, devices);
        }

        for (const auto& match : rig.matches) {
            REQUIRE(MatchAccess::rounds(*match).round_number() == round + 1);
            CHECK(MatchAccess::rounds(*match).last_round_faults().empty());
            CHECK(match->steps() == rig.matches[0]->steps());
            CHECK(match->checksum() == rig.matches[0]->checksum());
        }
    };

    // The clock starts with the turn, a step or two after the recording.
    const auto check_clock = [&](std::size_t slot, std::uint64_t whole_ms) {
        while (!rig.matches.at(slot)->recording_left_ms()) {
            rig.step_all(now_ms, devices);
        }

        CHECK(rig.matches.at(slot)->recording_left_ms().value() <= whole_ms);
        CHECK(rig.matches.at(slot)->recording_left_ms().value() + 2 * FRAME_MS >= whole_ms);
    };

    for (std::uint32_t round = 0; round < PLACEMENTS; ++round) {
        CAPTURE(round);
        const std::size_t owner = MatchAccess::rounds(*rig.matches[0]).online_local_team() != 0 ? 0 : 1;
        const std::size_t other = 1 - owner;
        const std::size_t before = rig.matches[0]->steps();
        const std::uint64_t start_ms = now_ms;
        rig.step_all(now_ms, devices);
        REQUIRE(rig.matches.at(owner)->recording_stage());
        CHECK_FALSE(rig.matches.at(other)->recording_stage());
        CHECK(MatchAccess::rounds(*rig.matches.at(other)).online_round_submitted());
        CHECK(rig.matches.at(other)->waiting_for_others());
        CHECK(MatchAccess::rounds(*rig.matches[0]).max_round_frames() > PLACEMENT_FRAMES);
        CHECK(MatchAccess::rounds(*rig.matches[1]).max_round_frames() ==
              MatchAccess::rounds(*rig.matches[0]).max_round_frames());
        check_clock(owner, PLACEMENT_MS);

        // The first worm of each team is placed by hand after a whole combat
        // turn would have run out. The second is left to the placement clock.
        const bool by_hand = round < 2;
        std::size_t recorded = 0;
        if (by_hand) {
            devices.at(owner).apply(wh::controls::PointerMotion{.dx = round == 0 ? 80 : -80, .dy = -150});
        }

        while (now_ms < start_ms + COMBAT_MS + 1000) {
            rig.step_all(now_ms, devices);
        }

        REQUIRE(rig.matches.at(owner)->recording_stage());
        CHECK(MatchAccess::rounds(*rig.matches.at(owner)).recording_stage_frames() > COMBAT_FRAMES);
        CHECK_FALSE(MatchAccess::rounds(*rig.matches.at(owner)).online_round_submitted());
        if (by_hand) {
            devices.at(owner).apply(
                wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            rig.step_all(now_ms, devices);
            devices.at(owner).apply(
                wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        }

        while (rig.matches.at(owner)->recording_stage()) {
            recorded = std::max(recorded, MatchAccess::rounds(*rig.matches.at(owner)).recording_stage_frames());
            rig.step_all(now_ms, devices);
        }

        CHECK((recorded + 2 < PLACEMENT_FRAMES) == by_hand);
        finish_round(round);
        // Nobody watches ten seconds of a player who did nothing.
        const std::size_t played = rig.matches[0]->steps() - before;
        CHECK((played > COMBAT_FRAMES) == by_hand);
    }

    // Fire held to the end of one log, and a key tapped in the other.
    const std::size_t before = rig.matches[0]->steps();
    rig.step_all(now_ms, devices);
    for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
        CHECK(rig.matches.at(slot)->recording_stage());
    }

    check_clock(0, COMBAT_MS);
    devices[0].apply(KeyEvent{.key = Key::SPACE, .down = true});
    devices[1].apply(KeyEvent{.key = Key::LEFT, .down = true});
    rig.step_all(now_ms, devices);
    devices[1].apply(KeyEvent{.key = Key::LEFT, .down = false});
    finish_round(PLACEMENTS);
    CHECK(rig.matches[0]->steps() - before >= COMBAT_FRAMES);
    CHECK(rig.matches[0]->steps() - before <= COMBAT_FRAMES + 2);
}

TEST_CASE("a simultaneous online match discards recording stage when omitted client enters REVEALING", "[app]") {
    RoundsRig rig(3, 2);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;

    // All three record. Peer 1 then stops, and the others' round closes
    // without it.
    constexpr std::uint64_t STOPS_MS = 1500;
    constexpr std::uint64_t LONGEST_MS = 40'000;
    while (now_ms < STOPS_MS) {
        rig.step_all(now_ms, devices);
    }

    REQUIRE(rig.matches[1]->recording_stage());
    while (now_ms < LONGEST_MS &&
           MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING) {
        rig.wires[1].pump();
        rig.step(0, now_ms, devices[0]);
        rig.step(2, now_ms, devices[2]);
        now_ms += FRAME_MS;
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::REVEALING);
    // Advance one service tick to flush CLOSE_LIST onto peer 1's wire without
    // pumping peer 2's reveal into the host.
    rig.matches[0]->advance(now_ms, devices[0]);
    const auto to_peer1 = rig.wires[0].host_end.take_outgoing();
    REQUIRE_FALSE(to_peer1.empty());
    rig.wires[0].client_end.push(to_peer1);
    now_ms += FRAME_MS;
    rig.step(1, now_ms, devices[1]);

    CHECK(MatchAccess::rounds(*rig.matches[1]).online_round_phase() == session::RoundPhase::REVEALING);
    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.matches[1]->waiting_for_others());
    CHECK_FALSE(rig.matches[1]->recording_left_ms().has_value());
}

TEST_CASE("a simultaneous online match submits empty spectator commit without starting RecordingStage", "[app]") {
    RoundsRig rig(3, 5, std::size_t{2});
    CHECK(MatchAccess::rounds(*rig.matches[2]).online_local_team() == 0);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;

    rig.step_all(now_ms, devices);
    CHECK_FALSE(rig.matches[2]->recording_stage());
    CHECK(MatchAccess::rounds(*rig.matches[2]).online_round_submitted());
    CHECK(rig.matches[2]->waiting_for_others());
    CHECK_FALSE(rig.matches[2]->recording_left_ms().has_value());

    // Peers 0 and 1 submit early; with spectator already committed, round auto-closes immediately.
    auto host_input = MatchAccess::rounds(*rig.matches[0]).finish_recording_stage();
    auto peer1_input = MatchAccess::rounds(*rig.matches[1]).finish_recording_stage();
    REQUIRE(host_input.has_value());
    REQUIRE(peer1_input.has_value());
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).submit_online_round(*host_input));
    REQUIRE(MatchAccess::rounds(*rig.matches[1]).submit_online_round(*peer1_input));

    for (int tick = 0; tick < 400 && (MatchAccess::rounds(*rig.matches[0]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[1]).round_number() == 0 ||
                                      MatchAccess::rounds(*rig.matches[2]).round_number() == 0);
         ++tick) {
        rig.step_all(now_ms, devices);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK(MatchAccess::rounds(*rig.matches[2]).round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
}

TEST_CASE("a simultaneous online match clamps a full recording stage and waits for the other player", "[app]") {
    RoundsRig rig(2, 1);
    Devices devices;
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).start_recording_stage().has_value());

    // 51 frames recorded on a 50-frame round before the match drives the
    // round: each frame here is advanced without it.
    std::uint64_t now_ms = 0;
    MatchAccess::advance_frame(*rig.matches[0], now_ms, devices);
    for (int step = 0; step < 51; ++step) {
        now_ms += FRAME_MS;
        MatchAccess::advance_frame(*rig.matches[0], now_ms, devices);
    }
    REQUIRE(MatchAccess::rounds(*rig.matches[0]).recording_stage_frames() == 51);

    // No time has passed, so this frame steps nothing: the round is driven
    // around it.
    rig.matches[0]->advance(now_ms, devices);
    CHECK_FALSE(rig.matches[0]->recording_stage());
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_submitted());
    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING);
    CHECK(rig.matches[0]->waiting_for_others());

    // The other player's machine has never been heard: it may still be loading.
    constexpr std::uint64_t LOADING_MS = 60'000;
    constexpr std::uint64_t GRACE_MS = 20'000;
    const std::uint64_t committed_ms = now_ms;
    while (now_ms < committed_ms + LOADING_MS) {
        now_ms += FRAME_MS;
        rig.step(0, now_ms, devices);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() == session::RoundPhase::COMMITTING);
    while (now_ms < committed_ms + LOADING_MS + GRACE_MS + 1000) {
        now_ms += FRAME_MS;
        rig.step(0, now_ms, devices);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).online_round_phase() != session::RoundPhase::COMMITTING);
}

TEST_CASE("a host that freezes during a play-out is given up on after a minute, whatever rounds open", "[app]") {
    const auto turn_end =
        GENERATE(wh::assets::WormheadTurnEndPolicy::SETTLE, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    constexpr std::uint8_t TURN_SECONDS = 10;
    constexpr std::uint64_t SECOND_MS = 1000;
    RoundsRig rig(2, TURN_SECONDS, std::nullopt, true, ending(turn_end));
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    play_to_the_play_out(rig, now_ms, devices);

    // The host does nothing more, with its connection open.
    const std::uint64_t frozen_ms = now_ms;
    std::uint64_t opened_ms = 0;
    while (now_ms < frozen_ms + 2 * MINUTE_MS && !rig.matches[1]->end()) {
        rig.pump(now_ms);
        rig.step(1, now_ms, devices[1]);
        if (opened_ms == 0 && MatchAccess::rounds(*rig.matches[1]).round_number() == 1) {
            opened_ms = now_ms;
        }

        now_ms += FRAME_MS;
    }

    // The next round opened well into the silence.
    REQUIRE(opened_ms > frozen_ms + 5 * SECOND_MS);
    CHECK(rig.matches[1]->end() == wh::game::MatchEnd::HOST_LOST);
    CHECK(now_ms - frozen_ms >= MINUTE_MS - 2 * SECOND_MS);
    CHECK(now_ms - frozen_ms <= MINUTE_MS + SECOND_MS);
}

TEST_CASE("a slow host whose play-out takes longer than a minute is waited for", "[app]") {
    const auto turn_end =
        GENERATE(wh::assets::WormheadTurnEndPolicy::SETTLE, wh::assets::WormheadTurnEndPolicy::IMMEDIATE);
    constexpr std::uint8_t TURN_SECONDS = 10;
    // A frame so late plays a quarter of a second of the match.
    constexpr std::uint64_t HOST_FRAME_MS = 2500;
    RoundsRig rig(2, TURN_SECONDS, std::nullopt, true, ending(turn_end));
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    play_to_the_play_out(rig, now_ms, devices);

    const std::uint64_t slow_ms = now_ms;
    while (now_ms < slow_ms + 4 * MINUTE_MS && MatchAccess::rounds(*rig.matches[0]).round_number() == 0) {
        rig.pump(now_ms);
        if ((now_ms - slow_ms) % HOST_FRAME_MS == 0) {
            rig.step(0, now_ms, devices[0]);
        }

        rig.step(1, now_ms, devices[1]);
        now_ms += FRAME_MS;
    }

    REQUIRE(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    CHECK(now_ms - slow_ms > MINUTE_MS);
    CHECK(MatchAccess::rounds(*rig.matches[1]).round_number() == 1);
    CHECK_FALSE(rig.matches[1]->end());
}

TEST_CASE("a finished simultaneous online match answers every question about its rounds", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 2;
    RoundsRig rig(2, TURN_SECONDS);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    const auto tell = rig.matches[0]->loading_peers();
    SECTION("finished while the players record") {
        rig.step_all(now_ms, devices);
        REQUIRE(rig.matches[0]->recording_stage());
    }
    SECTION("finished while it waits for the other player") {
        while (now_ms < MINUTE_MS && !rig.matches[0]->waiting_for_others()) {
            rig.step(0, now_ms, devices[0]);
            now_ms += FRAME_MS;
        }

        REQUIRE(rig.matches[0]->waiting_for_others());
    }
    SECTION("finished during the play-out") { play_to_the_play_out(rig, now_ms, devices); }

    for (std::size_t slot = 0; slot < rig.matches.size(); ++slot) {
        wh::game::Match& match = *rig.matches[slot];
        REQUIRE(match.finish_online(1).has_value());
        // Whose match it was stays true; nothing of a round goes on.
        CHECK(match.online());
        CHECK(match.online_host() == (slot == 0));
        CHECK_FALSE(match.simultaneous());
        CHECK_FALSE(match.recording_stage());
        CHECK_FALSE(match.waiting_for_others());
        CHECK_FALSE(MatchAccess::rounds(match).playing_out());
        CHECK_FALSE(match.recording_left_ms().has_value());
        CHECK_FALSE(match.typing());
        CHECK(match.sound() == nullptr);
        CHECK(match.take_new_round_faults().empty());
        CHECK_FALSE(match.take_lost_turn().has_value());
        CHECK(match.take_parted_peers().empty());
        CHECK(match.online_peer_name(1) == "Player1");
        CHECK(match.escape_menu() == wh::game::EscapeMenuShown::NONE);
        static_cast<void>(match.frame());
        CHECK_FALSE(match.finish_online(1).has_value());

        const std::size_t steps = match.steps();
        match.advance(now_ms + FRAME_MS, devices[slot]);
        CHECK(match.steps() == steps);
        CHECK_FALSE(match.recording_stage());
        CHECK_FALSE(match.waiting_for_others());
    }

    // The loading screen's way to the peers leads nowhere now.
    tell(100, now_ms);
    CHECK_FALSE(rig.matches[0]->loading_peers());
}

TEST_CASE("a match not shown yet plays the round the others closed without it once it is shown", "[app]") {
    RoundsRig rig(3, 1, std::nullopt, false);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;
    for (const std::size_t slot : {std::size_t{0}, std::size_t{1}}) {
        REQUIRE(rig.matches[slot]->show(wh::game::test::WIDTH, wh::game::test::HEIGHT, {}));
    }

    // The others wait for the third player, then play the round without them.
    const auto opened = [](const auto& match) { return MatchAccess::rounds(*match).round_number() == 1; };
    while (now_ms < 2 * MINUTE_MS && !opened(rig.matches[0])) {
        rig.step_all(now_ms, devices);
    }

    REQUIRE(opened(rig.matches[0]));
    wh::game::Match& late = *rig.matches[2];
    CHECK(MatchAccess::rounds(late).online_round_phase() == session::RoundPhase::COMPLETE);
    CHECK_FALSE(MatchAccess::rounds(late).playing_out());
    CHECK(late.steps() == 0);
    REQUIRE(late.show(wh::game::test::WIDTH, wh::game::test::HEIGHT, {}));
    for (const std::uint64_t until = now_ms + MINUTE_MS; now_ms < until && !opened(rig.matches[2]);) {
        rig.step_all(now_ms, devices);
    }

    CHECK(opened(rig.matches[2]));
    CHECK(MatchAccess::rounds(late).last_round_left_out());
    CHECK(late.take_parted_peers().empty());
    CHECK_FALSE(late.end());
}

TEST_CASE("a simultaneous online match records nothing before it is shown, and still answers the others", "[app]") {
    // Two teams and somebody who watches.
    RoundsRig rig(3, 1, std::size_t{2}, false);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;
    constexpr std::uint64_t LOADING_MS = 2000;
    while (now_ms < LOADING_MS) {
        rig.step_all(now_ms, devices);
    }

    for (const auto& match : rig.matches) {
        const auto& rounds = MatchAccess::rounds(*match);
        CHECK_FALSE(rounds.online_round_submitted());
        CHECK(rounds.online_round_phase() == session::RoundPhase::COMMITTING);
        CHECK_FALSE(match->waiting_for_others());
        CHECK_FALSE(match->take_lost_turn().has_value());
    }

    // The host tells the others that it is there.
    constexpr std::uint64_t A_WHILE_MS = 1500;
    for (const std::uint64_t until = now_ms + A_WHILE_MS; now_ms < until; now_ms += FRAME_MS) {
        rig.step(0, now_ms, devices[0]);
    }

    const auto told = rig.wires[0].host_end.take_outgoing();
    CHECK_FALSE(told.empty());
    rig.wires[0].client_end.push(told);
    for (const auto& match : rig.matches) {
        REQUIRE(match->show(wh::game::test::WIDTH, wh::game::test::HEIGHT, {}));
    }

    rig.step_all(now_ms, devices);
    CHECK(rig.matches[0]->recording_stage());
    CHECK(rig.matches[1]->recording_stage());
    CHECK(MatchAccess::rounds(*rig.matches[2]).online_round_submitted());
    while (now_ms < MINUTE_MS && MatchAccess::rounds(*rig.matches[0]).round_number() == 0) {
        rig.step_all(now_ms, devices);
    }

    CHECK(MatchAccess::rounds(*rig.matches[0]).round_number() == 1);
    for (const auto& match : rig.matches) {
        CHECK_FALSE(match->take_lost_turn().has_value());
        CHECK(match->take_parted_peers().empty());
    }
}
