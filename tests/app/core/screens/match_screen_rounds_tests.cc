// SPDX-License-Identifier: GPL-3.0-or-later
// The match screen over a simultaneous online match of several machines in one
// process.
#include <screens/match_screen.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/game/match/match.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <support/gpu_support.hh>
#include <support/match_access.hh>
#include <support/rounds_rig.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace {

namespace lobby = wh::protocol::lobby;

using wh::app::MatchScreen;
using wh::controls::Devices;
using wh::controls::Key;
using wh::controls::KeyEvent;
using wh::game::test::FRAME_MS;
using wh::game::test::HEIGHT;
using wh::game::test::MatchAccess;
using wh::game::test::RoundsRig;
using wh::game::test::WIDTH;

constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

}  // namespace

TEST_CASE("MatchScreen drives simultaneous rounds, Escape Quit and HOST_LOST", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::gpu::testing::GPU gpu = wh::gpu::testing::make_gpu();
    constexpr wh::sdl::PixelSize SCREEN_SIZE{.width = WIDTH, .height = HEIGHT};

    RoundsRig rig(2, 1, std::nullopt, false);
    MatchScreen host =
        wh::gpu::testing::must(MatchScreen::create(std::move(*rig.matches[0]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    MatchScreen guest =
        wh::gpu::testing::must(MatchScreen::create(std::move(*rig.matches[1]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    Devices host_devices;
    Devices guest_devices;
    std::uint64_t now_ms = 0;

    for (int tick = 0; tick < 500 && (MatchAccess::rounds(host.match()).round_number() == 0 ||
                                      MatchAccess::rounds(guest.match()).round_number() == 0);
         ++tick) {
        rig.pump();
        host.advance(now_ms, host_devices);
        guest.advance(now_ms, guest_devices);
        rig.pump();
        now_ms += FRAME_MS;
    }
    REQUIRE(MatchAccess::rounds(host.match()).round_number() == 1);
    REQUIRE(MatchAccess::rounds(guest.match()).round_number() == 1);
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
    RoundsRig quit_rig(3, 5, std::size_t{2}, false);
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
