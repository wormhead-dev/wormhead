// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/loop_rig.hh>
#include <screens/match_screen.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

using wh::app::MatchScreen;
using wh::app::test::FRAME_MS;
using wh::app::test::HEIGHT;
using wh::app::test::LoopRig;
using wh::app::test::WIDTH;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;

constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

}  // namespace

TEST_CASE("SimultaneousRoundLoop drives two rounds, each as long as the scheme's turn", "[app]") {
    LoopRig rig(2, 1);
    REQUIRE(rig.matches[0]->online_host());
    CHECK_FALSE(rig.matches[1]->online_host());
    CHECK(rig.matches[0]->online_local_team() == 1);
    CHECK(rig.matches[1]->online_local_team() == 2);
    CHECK(rig.matches[0]->max_round_frames() == 50);

    const std::uint32_t start_checksum = rig.matches[0]->checksum();
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 100;

    for (std::uint32_t round = 0; round < 2; ++round) {
        devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = true});
        devices[1].apply(KeyEvent{.key = round == 0 ? Key::RIGHT : Key::LEFT, .down = true});

        rig.step_all(now_ms, devices);
        CHECK(rig.matches[0]->recording_stage());
        CHECK(rig.matches[1]->recording_stage());
        CHECK_FALSE(rig.loops[0].waiting_for_others());
        // The clock is the recording's own: a frame recorded is a frame gone.
        const auto remaining = rig.matches[0]->recording_left_ms();
        REQUIRE(remaining.has_value());
        CHECK(remaining.value() + (rig.matches[0]->recording_stage_frames() * FRAME_MS) == std::uint64_t{1000});

        for (int tick = 0;
             tick < 500 && (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
             ++tick) {
            if (tick == 20) {
                devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = false});
                devices[1].apply(KeyEvent{.key = round == 0 ? Key::RIGHT : Key::LEFT, .down = false});
            }
            rig.step_all(now_ms, devices);
        }

        REQUIRE(rig.matches[0]->round_number() == round + 1);
        REQUIRE(rig.matches[1]->round_number() == round + 1);
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        CHECK(rig.matches[0]->last_round_faults().empty());
        CHECK(rig.matches[1]->last_round_faults().empty());
        CHECK_FALSE(rig.loops[0].waiting_for_others());
        CHECK_FALSE(rig.loops[1].waiting_for_others());
    }

    CHECK(rig.matches[0]->checksum() != start_checksum);

    // Confirm the client's recorded movement changed the play-out outcome
    // relative to an identical baseline where only the host holds keys.
    LoopRig host_only(2, 1);
    std::vector<Devices> host_only_devices(2);
    std::uint64_t baseline_ms = 100;
    for (std::uint32_t round = 0; round < 2; ++round) {
        host_only_devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = true});
        host_only.step_all(baseline_ms, host_only_devices);
        for (int tick = 0; tick < 500 && (host_only.matches[0]->round_number() == round ||
                                          host_only.matches[1]->round_number() == round);
             ++tick) {
            if (tick == 20) {
                host_only_devices[0].apply(KeyEvent{.key = round == 0 ? Key::LEFT : Key::RIGHT, .down = false});
            }
            host_only.step_all(baseline_ms, host_only_devices);
        }
        REQUIRE(host_only.matches[0]->round_number() == round + 1);
        REQUIRE(host_only.matches[1]->round_number() == round + 1);
    }
    CHECK(rig.matches[0]->checksum() != host_only.matches[0]->checksum());
}

TEST_CASE("SimultaneousRoundLoop waits for a client that starts late so its input plays out", "[app]") {
    constexpr std::uint64_t ONE_WAY_DELAY_MS = 120;
    constexpr std::uint64_t CLIENT_START_LAG_MS = 120;

    const auto run_delayed = [&](bool client_moves) -> std::uint32_t {
        LoopRig rig(2, 1);
        std::vector<Devices> devices(2);
        std::uint64_t now_ms = 0;

        // Play round 0 first so the opening settle finishes and both teams
        // hold active turns going into round 1.
        for (int tick = 0; tick < 600 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0);
             ++tick) {
            rig.step_all(now_ms, devices);
        }
        REQUIRE(rig.matches[0]->round_number() == 1);
        REQUIRE(rig.matches[1]->round_number() == 1);

        // Enable network latency and start the client late for round 1.
        rig.wires[0].delay_ms = ONE_WAY_DELAY_MS;
        const std::uint64_t round1_host_start_ms = now_ms;
        if (client_moves) {
            devices[1].apply(KeyEvent{.key = Key::LEFT, .down = true});
        }

        bool saw_open_past_host_turn = false;
        bool saw_revealing = false;
        for (int tick = 0; tick < 600 && (rig.matches[0]->round_number() == 1 || rig.matches[1]->round_number() == 1);
             ++tick) {
            rig.pump(now_ms);
            rig.step(0, now_ms, devices[0]);
            if (now_ms >= round1_host_start_ms + CLIENT_START_LAG_MS) {
                rig.step(1, now_ms, devices[1]);
            }
            rig.pump(now_ms);
            if (now_ms >= round1_host_start_ms + 1000 &&
                rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING) {
                saw_open_past_host_turn = true;
            }
            if (rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING) {
                saw_revealing = true;
            }
            now_ms += FRAME_MS;
        }

        REQUIRE(saw_open_past_host_turn);
        REQUIRE(saw_revealing);
        REQUIRE(rig.matches[0]->round_number() == 2);
        REQUIRE(rig.matches[1]->round_number() == 2);
        CHECK(rig.matches[0]->last_round_faults().empty());
        CHECK(rig.matches[1]->last_round_faults().empty());
        CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
        return rig.matches[0]->checksum();
    };

    const std::uint32_t idle_checksum = run_delayed(false);
    const std::uint32_t moved_checksum = run_delayed(true);
    CHECK(moved_checksum != idle_checksum);
}

TEST_CASE("SimultaneousRoundLoop goes on without a client that has stopped", "[app]") {
    constexpr std::uint64_t STOPS_MS = 2000;
    constexpr std::uint64_t WAITED_MS = 10'000;
    constexpr std::uint64_t GRACE_MS = 20'000;
    LoopRig rig(2, 4);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    while (now_ms < STOPS_MS) {
        rig.step_all(now_ms, devices);
    }

    REQUIRE(rig.matches[1]->recording_stage());
    while (now_ms < WAITED_MS + GRACE_MS) {
        rig.step(0, now_ms, devices[0]);
        rig.pump();
        CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
        now_ms += FRAME_MS;
    }

    while (now_ms < STOPS_MS + WAITED_MS + GRACE_MS + 1000 &&
           rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING) {
        rig.step(0, now_ms, devices[0]);
        rig.pump();
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->online_round_phase() != session::RoundPhase::COMMITTING);
    // Client resumes and receives the completed round while still recording.
    for (int tick = 0; tick < 1000 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0);
         ++tick) {
        rig.step_all(now_ms, devices);
    }

    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[1]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("SimultaneousRoundLoop sends a Settle surrender's recording early and plays the round out", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 20;
    constexpr std::uint64_t TURN_MS = std::uint64_t{TURN_SECONDS} * 1000;
    constexpr std::uint64_t SURRENDERS_MS = 6200;
    constexpr int MOST_TICKS = 4000;
    LoopRig rig(2, TURN_SECONDS);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;
    std::optional<std::uint64_t> sent_ms;
    for (int tick = 0; tick < MOST_TICKS && !(rig.matches[0]->end() && rig.matches[1]->end()); ++tick) {
        // Select Surrender after Skip Go, then use it.
        devices[0].apply(KeyEvent{.key = Key::F12, .down = now_ms == 6000 || now_ms == 6100});
        devices[0].apply(KeyEvent{.key = Key::SPACE, .down = now_ms == SURRENDERS_MS});
        rig.step_all(now_ms, devices);
        if (!sent_ms && rig.matches[0]->online_round_submitted()) {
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
    CHECK(rig.matches[0]->last_round_faults().empty());
    CHECK(rig.matches[1]->last_round_faults().empty());
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("SimultaneousRoundLoop gives each placement ten seconds and combat the scheme's turn", "[app]") {
    constexpr std::uint8_t TURN_SECONDS = 2;
    constexpr std::uint64_t COMBAT_MS = 2000;
    constexpr std::uint64_t PLACEMENT_MS = 10000;
    constexpr std::size_t COMBAT_FRAMES = 100;
    constexpr std::size_t PLACEMENT_FRAMES = 500;
    constexpr std::uint32_t PLACEMENTS = 4;
    LoopRig rig(2, TURN_SECONDS, std::nullopt, true,
                {.turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE, .place_by_hand = true});
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;

    const auto finish_round = [&](std::uint32_t round) {
        for (std::size_t tick = 0; tick < 3 * PLACEMENT_FRAMES &&
                                   (rig.matches[0]->round_number() == round || rig.matches[1]->round_number() == round);
             ++tick) {
            rig.step_all(now_ms, devices);
        }

        for (const auto& match : rig.matches) {
            REQUIRE(match->round_number() == round + 1);
            CHECK(match->last_round_faults().empty());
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
        const std::size_t owner = rig.matches[0]->online_local_team() != 0 ? 0 : 1;
        const std::size_t other = 1 - owner;
        const std::size_t before = rig.matches[0]->steps();
        const std::uint64_t start_ms = now_ms;
        rig.step_all(now_ms, devices);
        REQUIRE(rig.matches.at(owner)->recording_stage());
        CHECK_FALSE(rig.matches.at(other)->recording_stage());
        CHECK(rig.matches.at(other)->online_round_submitted());
        CHECK(rig.loops.at(other).waiting_for_others());
        CHECK(rig.matches[0]->max_round_frames() > PLACEMENT_FRAMES);
        CHECK(rig.matches[1]->max_round_frames() == rig.matches[0]->max_round_frames());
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
        CHECK(rig.matches.at(owner)->recording_stage_frames() > COMBAT_FRAMES);
        CHECK_FALSE(rig.matches.at(owner)->online_round_submitted());
        if (by_hand) {
            devices.at(owner).apply(
                wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            rig.step_all(now_ms, devices);
            devices.at(owner).apply(
                wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        }

        while (rig.matches.at(owner)->recording_stage()) {
            recorded = std::max(recorded, rig.matches.at(owner)->recording_stage_frames());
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

TEST_CASE("SimultaneousRoundLoop discards recording stage when omitted client enters REVEALING", "[app]") {
    LoopRig rig(3, 2);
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
    while (now_ms < LONGEST_MS && rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING) {
        rig.wires[1].pump();
        rig.step(0, now_ms, devices[0]);
        rig.step(2, now_ms, devices[2]);
        now_ms += FRAME_MS;
    }

    REQUIRE(rig.matches[0]->online_round_phase() == session::RoundPhase::REVEALING);
    // Advance one service tick to flush CLOSE_LIST onto peer 1's wire without
    // pumping peer 2's reveal into the host.
    rig.matches[0]->advance(now_ms, devices[0]);
    const auto to_peer1 = rig.wires[0].host_end.take_outgoing();
    REQUIRE_FALSE(to_peer1.empty());
    rig.wires[0].client_end.push(to_peer1);
    now_ms += FRAME_MS;
    rig.step(1, now_ms, devices[1]);

    CHECK(rig.matches[1]->online_round_phase() == session::RoundPhase::REVEALING);
    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.loops[1].waiting_for_others());
    CHECK_FALSE(rig.matches[1]->recording_left_ms().has_value());
}

TEST_CASE("SimultaneousRoundLoop submits empty spectator commit without starting RecordingStage", "[app]") {
    LoopRig rig(3, 5, std::size_t{2});
    CHECK(rig.matches[2]->online_local_team() == 0);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;

    rig.step_all(now_ms, devices);
    CHECK_FALSE(rig.matches[2]->recording_stage());
    CHECK(rig.matches[2]->online_round_submitted());
    CHECK(rig.loops[2].waiting_for_others());
    CHECK_FALSE(rig.matches[2]->recording_left_ms().has_value());

    // Peers 0 and 1 submit early; with spectator already committed, round auto-closes immediately.
    auto host_input = rig.matches[0]->finish_recording_stage();
    auto peer1_input = rig.matches[1]->finish_recording_stage();
    REQUIRE(host_input.has_value());
    REQUIRE(peer1_input.has_value());
    REQUIRE(rig.matches[0]->submit_online_round(*host_input));
    REQUIRE(rig.matches[1]->submit_online_round(*peer1_input));

    for (int tick = 0; tick < 400 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0 ||
                                      rig.matches[2]->round_number() == 0);
         ++tick) {
        rig.step_all(now_ms, devices);
    }

    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[1]->round_number() == 1);
    CHECK(rig.matches[2]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[2]->checksum());
}

TEST_CASE("SimultaneousRoundLoop clamps a full recording stage and waits for the other player", "[app]") {
    LoopRig rig(2, 1);
    Devices devices;
    REQUIRE(rig.matches[0]->start_recording_stage().has_value());

    // Pre-record 51 frames externally on a 50-frame round before the loop sees it.
    std::uint64_t now_ms = 0;
    rig.matches[0]->advance(now_ms, devices);
    for (int step = 0; step < 51; ++step) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, devices);
    }
    REQUIRE(rig.matches[0]->recording_stage_frames() == 51);

    rig.loops[0].before_advance(*rig.matches[0]);
    rig.loops[0].after_advance(*rig.matches[0]);
    CHECK_FALSE(rig.matches[0]->recording_stage());
    CHECK(rig.matches[0]->online_round_submitted());
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    CHECK(rig.loops[0].waiting_for_others());

    // The other player's machine has never been heard: it may still be loading.
    constexpr std::uint64_t LOADING_MS = 60'000;
    constexpr std::uint64_t GRACE_MS = 20'000;
    const std::uint64_t committed_ms = now_ms;
    while (now_ms < committed_ms + LOADING_MS) {
        now_ms += FRAME_MS;
        rig.step(0, now_ms, devices);
    }

    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    while (now_ms < committed_ms + LOADING_MS + GRACE_MS + 1000) {
        now_ms += FRAME_MS;
        rig.step(0, now_ms, devices);
    }

    CHECK(rig.matches[0]->online_round_phase() != session::RoundPhase::COMMITTING);
}

TEST_CASE("MatchScreen drives simultaneous rounds, Escape Quit and HOST_LOST", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::gpu::testing::GPU gpu = wh::gpu::testing::make_gpu();
    constexpr wh::sdl::PixelSize SCREEN_SIZE{.width = WIDTH, .height = HEIGHT};

    LoopRig rig(2, 1, std::nullopt, false);
    MatchScreen host =
        wh::gpu::testing::must(MatchScreen::create(std::move(*rig.matches[0]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    MatchScreen guest =
        wh::gpu::testing::must(MatchScreen::create(std::move(*rig.matches[1]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    Devices host_devices;
    Devices guest_devices;
    std::uint64_t now_ms = 0;

    for (int tick = 0; tick < 500 && (host.match().round_number() == 0 || guest.match().round_number() == 0); ++tick) {
        rig.pump();
        host.advance(now_ms, host_devices);
        guest.advance(now_ms, guest_devices);
        rig.pump();
        now_ms += FRAME_MS;
    }
    REQUIRE(host.match().round_number() == 1);
    REQUIRE(guest.match().round_number() == 1);
    CHECK(host.match().checksum() == guest.match().checksum());

    // Losing the host while recording ends the client screen with HOST_LOST.
    guest.advance(now_ms, guest_devices);
    REQUIRE(guest.match().recording_stage());
    rig.wires[0].host_end.lost();
    rig.wires[0].client_end.lost();
    for (int tick = 0; tick < 60 && !guest.left(); ++tick) {
        now_ms += FRAME_MS;
        guest.advance(now_ms, guest_devices);
    }
    REQUIRE(guest.left());
    CHECK(guest.match().end() == wh::game::MatchEnd::HOST_LOST);
    CHECK_FALSE(guest.waiting_for_others());
    CHECK_FALSE(guest.simultaneous_round_remaining_ms().has_value());
    const auto lost_end = guest.finish_online(1);
    REQUIRE(lost_end.has_value());
    CHECK(lost_end.value().over.end == lobby::RoundEnd::UNFINISHED);
    CHECK_FALSE(lost_end.value().over.counted);

    // On a spectator waiting in COMMITTING after its empty commit, Escape -> Quit fades to ROUND_ENDED.
    LoopRig quit_rig(3, 5, std::size_t{2}, false);
    MatchScreen quit_host = wh::gpu::testing::must(
        MatchScreen::create(std::move(*quit_rig.matches[2]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    Devices quit_devices;
    std::uint64_t quit_ms = 0;
    quit_host.advance(quit_ms, quit_devices);
    REQUIRE(quit_host.waiting_for_others());

    auto press_escape = [&] {
        quit_devices.apply(KeyEvent{.key = Key::ESCAPE, .down = true});
        quit_ms += FRAME_MS;
        quit_host.advance(quit_ms, quit_devices);
        quit_devices.apply(KeyEvent{.key = Key::ESCAPE, .down = false});
        quit_ms += FRAME_MS;
        quit_host.advance(quit_ms, quit_devices);
    };
    auto click = [&](std::int32_t dy) {
        quit_devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
        quit_devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
        quit_ms += FRAME_MS;
        quit_host.advance(quit_ms, quit_devices);
        quit_devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
        quit_ms += FRAME_MS;
        quit_host.advance(quit_ms, quit_devices);
    };
    press_escape();
    REQUIRE(quit_host.match().escape_menu() == wh::game::EscapeMenuShown::MENU);
    click(1000);
    static_cast<void>(quit_host.take_volume());
    for (int step = 0; step < 500 && quit_host.match().escape_menu() == wh::game::EscapeMenuShown::MENU; ++step) {
        click(-2);
    }
    REQUIRE(quit_host.match().escape_menu() == wh::game::EscapeMenuShown::CONFIRMATION);
    click(0);
    for (int tick = 0; tick < 200 && !quit_host.left(); ++tick) {
        quit_ms += FRAME_MS;
        quit_host.advance(quit_ms, quit_devices);
    }
    CHECK(quit_host.left());
    CHECK(quit_host.match().end() == wh::game::MatchEnd::ROUND_ENDED);
}
