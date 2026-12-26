// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/match_screen.hh>
#include <screens/simultaneous_round_loop.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/stream_link.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <support/builtin_schemes_program.hh>
#include <support/gpu_support.hh>
#include <support/installed_schemes.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

using wh::app::MatchScreen;
using wh::app::SimultaneousRoundLoop;
using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::OnlineRound;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;

constexpr std::uint32_t SEED = 0x5A17;
constexpr std::int32_t LOGIC_VERSION = 500;
constexpr std::int32_t WIDTH = 320;
constexpr std::int32_t HEIGHT = 240;
constexpr std::uint64_t FRAME_MS = FrameClock::FRAME_MS;
constexpr std::string_view LIBRARY_MAP = "Arena";
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

OnlineTeam human_team(std::uint8_t player, std::uint8_t colour, std::string_view name) {
    constexpr std::size_t PLAYER = 0x00;
    constexpr std::size_t ALLIANCE = 0x01;
    constexpr std::size_t NAME = 0x03;
    constexpr std::size_t WORMS = 0x98;
    constexpr std::size_t TAKES_PART = 0x124;

    OnlineTeam selector{};
    selector[PLAYER] = player;
    selector[ALLIANCE] = colour;
    std::ranges::transform(name, std::next(selector.begin(), NAME),
                           [](char c) { return static_cast<std::uint8_t>(c); });
    selector[WORMS] = 2;
    selector[TAKES_PART] = 1;
    return selector;
}

OnlineChoices simultaneous_choices(std::size_t peer_count, std::uint8_t local_slot, std::uint8_t turn_seconds,
                                   std::size_t team_count) {
    constexpr std::int32_t INTERMEDIATE = 2;

    OnlineChoices choices;
    const wh::assets::SchemeBody scheme = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE);
    std::ranges::copy(scheme.bytes, choices.scheme.begin());
    choices.scheme.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::TURN_TIME)) = turn_seconds;
    choices.builtin_scheme = -1;

    const lobby::VersionBlob blob = lobby::encode_version_info({});
    for (std::size_t row = 0; row < peer_count; ++row) {
        auto& player = choices.players.at(row);
        const std::string nick = std::format("Player{}", row);
        std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                               [](char c) { return static_cast<std::uint8_t>(c); });
        std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
        player.at(lobby::row::PRESENT) = 1;
    }

    for (std::size_t team = 0; team < team_count; ++team) {
        choices.teams.at(team) =
            human_team(static_cast<std::uint8_t>(team), static_cast<std::uint8_t>(team), std::format("Team{}", team));
    }

    choices.map_name = LIBRARY_MAP;
    choices.map_flag = wh::assets::named_map_cavern(LIBRARY_MAP);
    choices.seed = SEED;
    choices.logic_version = LOGIC_VERSION;
    choices.from_wormnet = true;
    choices.local_slot = local_slot;
    choices.local_name = std::format("Player{}", local_slot);
    choices.wormhead_rules = wh::assets::write_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                               .turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE})
                                 .value();
    return choices;
}

struct StreamWire {
    session::StreamLink host_end;
    session::StreamLink client_end;

    void pump() {
        const auto to_client = host_end.take_outgoing();
        if (!to_client.empty()) {
            client_end.push(to_client);
        }

        const auto to_host = client_end.take_outgoing();
        if (!to_host.empty()) {
            host_end.push(to_host);
        }
    }
};

struct LoopRig {
    explicit LoopRig(std::size_t peer_count, std::uint8_t turn_seconds = 1,
                     std::optional<std::size_t> team_count = std::nullopt, bool show = true)
        : wires(peer_count - 1)
        , loops(peer_count) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        wh::testing::install_match_files(game);
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

        const std::size_t teams = team_count.value_or(peer_count);
        const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
        const auto bindings = wh::controls::default_bindings();
        for (std::size_t slot = 0; slot < peer_count; ++slot) {
            std::vector<session::Link*> links;
            if (slot == 0) {
                for (StreamWire& wire : wires) {
                    links.push_back(&wire.host_end);
                }
            } else {
                links.push_back(&wires.at(slot - 1).client_end);
            }

            auto match = Match::start_online(
                OnlineRound{
                    .choices = simultaneous_choices(peer_count, static_cast<std::uint8_t>(slot), turn_seconds, teams),
                    .links = std::move(links),
                    .before = std::nullopt,
                    .rounds_before = 0},
                game.folder().root(), builtins, bindings);
            REQUIRE(match.has_value());
            match->set_backend(wh::game::DrawBackend::CPU);
            if (show) {
                REQUIRE(match->show(WIDTH, HEIGHT, {}));
            }
            matches.push_back(std::make_unique<Match>(std::move(*match)));
        }
    }

    void pump() {
        for (StreamWire& wire : wires) {
            wire.pump();
        }
    }

    void step(std::size_t slot, std::uint64_t now_ms, Devices& devices) {
        loops.at(slot).before_advance(*matches.at(slot), now_ms);
        matches.at(slot)->advance(now_ms, devices);
        loops.at(slot).after_advance(*matches.at(slot), now_ms);
    }

    void step_all(std::uint64_t& now_ms, std::vector<Devices>& devices) {
        pump();
        for (std::size_t slot = 0; slot < matches.size(); ++slot) {
            step(slot, now_ms, devices.at(slot));
        }
        pump();
        now_ms += FRAME_MS;
    }

    SyntheticGame game;
    std::vector<StreamWire> wires;
    std::vector<SimultaneousRoundLoop> loops;
    std::vector<std::unique_ptr<Match>> matches;
};

}  // namespace

TEST_CASE("SimultaneousRoundLoop drives two rounds and expires commits at the scheme deadline", "[app]") {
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

        const std::uint64_t round_start = now_ms;
        rig.step_all(now_ms, devices);
        CHECK(rig.matches[0]->recording_stage());
        CHECK(rig.matches[1]->recording_stage());
        CHECK_FALSE(rig.loops[0].waiting_for_others());
        const auto remaining = rig.loops[0].round_remaining_ms(round_start);
        REQUIRE(remaining.has_value());
        CHECK(remaining.value() <= std::uint64_t{1000});
        if (round == 0) {
            CHECK(remaining.value() == std::uint64_t{1000});
            // Non-monotonic timestamps clamp elapsed time to 0 instead of underflowing.
            CHECK(rig.loops[0].round_remaining_ms(round_start - 1) == std::uint64_t{1000});
        }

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
}

TEST_CASE("SimultaneousRoundLoop closes omitted client on host clock expiry", "[app]") {
    LoopRig rig(2, 1);
    std::vector<Devices> devices(2);
    std::uint64_t now_ms = 0;

    // Client starts recording once, then stops advancing while the host clock runs out.
    rig.step(0, now_ms, devices[0]);
    rig.step(1, now_ms, devices[1]);
    REQUIRE(rig.matches[1]->recording_stage());
    rig.pump();
    now_ms += FRAME_MS;

    for (int tick = 0; tick < 60 && rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING; ++tick) {
        rig.step(0, now_ms, devices[0]);
        rig.pump();
        now_ms += FRAME_MS;
    }

    CHECK(rig.matches[0]->online_round_phase() != session::RoundPhase::COMMITTING);
    // Client resumes and receives the completed round while still recording.
    for (int tick = 0; tick < 400 && (rig.matches[0]->round_number() == 0 || rig.matches[1]->round_number() == 0);
         ++tick) {
        rig.step_all(now_ms, devices);
    }

    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.matches[0]->round_number() == 1);
    CHECK(rig.matches[1]->round_number() == 1);
    CHECK(rig.matches[0]->checksum() == rig.matches[1]->checksum());
}

TEST_CASE("SimultaneousRoundLoop discards recording stage when omitted client enters REVEALING", "[app]") {
    LoopRig rig(3, 2);
    std::vector<Devices> devices(3);
    std::uint64_t now_ms = 0;

    // All three start recording; host and peer 2 submit early, host closes omitting peer 1.
    for (std::size_t slot = 0; slot < 3; ++slot) {
        rig.step(slot, now_ms, devices[slot]);
        REQUIRE(rig.matches[slot]->recording_stage());
    }
    now_ms += FRAME_MS;

    auto host_input = rig.matches[0]->finish_recording_stage();
    auto peer2_input = rig.matches[2]->finish_recording_stage();
    REQUIRE(host_input.has_value());
    REQUIRE(peer2_input.has_value());
    REQUIRE(rig.matches[0]->submit_online_round(*host_input));
    REQUIRE(rig.matches[2]->submit_online_round(*peer2_input));
    rig.matches[2]->advance(now_ms, devices[2]);
    rig.wires[1].pump();
    rig.matches[0]->advance(now_ms, devices[0]);
    REQUIRE(rig.matches[0]->close_online_round(now_ms).has_value());
    // Advance one service tick to flush CLOSE_LIST onto peer 1's wire without
    // pumping peer 2's reveal into the host.
    now_ms += FRAME_MS;
    rig.matches[0]->advance(now_ms, devices[0]);
    const auto to_peer1 = rig.wires[0].host_end.take_outgoing();
    REQUIRE_FALSE(to_peer1.empty());
    rig.wires[0].client_end.push(to_peer1);
    now_ms += FRAME_MS;
    rig.step(1, now_ms, devices[1]);

    CHECK(rig.matches[1]->online_round_phase() == session::RoundPhase::REVEALING);
    CHECK_FALSE(rig.matches[1]->recording_stage());
    CHECK(rig.loops[1].waiting_for_others());
    CHECK_FALSE(rig.loops[1].round_remaining_ms(now_ms).has_value());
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
    CHECK_FALSE(rig.loops[2].round_remaining_ms(now_ms).has_value());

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

TEST_CASE("SimultaneousRoundLoop clamps a full recording stage and waits for the host deadline", "[app]") {
    LoopRig rig(2, 1);
    Devices devices;
    REQUIRE(rig.matches[0]->start_recording_stage().has_value());

    // Pre-record 51 frames externally on a 50-frame round before anchoring the loop clock.
    std::uint64_t now_ms = 0;
    rig.matches[0]->advance(now_ms, devices);
    for (int step = 0; step < 51; ++step) {
        now_ms += FRAME_MS;
        rig.matches[0]->advance(now_ms, devices);
    }
    REQUIRE(rig.matches[0]->recording_stage_frames() == 51);

    rig.loops[0].before_advance(*rig.matches[0], now_ms);
    rig.loops[0].after_advance(*rig.matches[0], now_ms);
    CHECK_FALSE(rig.matches[0]->recording_stage());
    CHECK(rig.matches[0]->online_round_submitted());
    // Host has not reached its 1000 ms wall-clock deadline yet, so it keeps COMMITTING open.
    CHECK(rig.matches[0]->online_round_phase() == session::RoundPhase::COMMITTING);
    CHECK(rig.loops[0].waiting_for_others());

    // Once the wall-clock deadline passes, the host closes COMMITTING.
    now_ms += 1000;
    rig.step(0, now_ms, devices);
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
    CHECK_FALSE(guest.simultaneous_round_remaining_ms(now_ms).has_value());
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
