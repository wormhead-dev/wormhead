// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/events.hh>
#include <wh/sdl/input/gamepads.hh>

#include <support/virtual_gamepad.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::sdl::GamepadAxisMoved;
using wh::sdl::GamepadButtonChanged;
using wh::sdl::GamepadConnected;
using wh::sdl::Gamepads;
using wh::sdl::poll_event;
using wh::sdl::wait_event;
using wh::test::VirtualGamepad;

namespace {

using GamepadHappened = std::variant<GamepadConnected, GamepadButtonChanged, GamepadAxisMoved>;
using Polled = std::vector<GamepadHappened>;

}  // namespace

// What a failed check shows.
template <>
struct Catch::StringMaker<GamepadHappened> {
    static std::string convert(const GamepadHappened& happened) {
        if (const auto* connected = std::get_if<GamepadConnected>(&happened)) {
            return std::format("gamepad {} {}", connected->gamepad, connected->connected ? "connected" : "removed");
        }

        if (const auto* changed = std::get_if<GamepadButtonChanged>(&happened)) {
            return std::format("gamepad {} button {} {}", changed->gamepad, std::to_underlying(changed->button),
                               changed->down ? "down" : "up");
        }

        const auto& moved = std::get<GamepadAxisMoved>(happened);
        return std::format("gamepad {} axis {} at {}", moved.gamepad, std::to_underlying(moved.axis), moved.value);
    }
};

namespace {

std::uint8_t gamepad_of(const GamepadHappened& happened) {
    return std::visit([](const auto& event) { return event.gamepad; }, happened);
}

// The gamepad events of the `watched` slots polled until the queue is empty. The
// machine's own gamepads, in the other slots, are left out, and so are the
// virtual gamepad's triggers, which move as it opens.
Polled polled(Gamepads& gamepads, const std::vector<std::uint8_t>& watched) {
    Polled happened;
    while (auto event = poll_event(gamepads)) {
        std::optional<GamepadHappened> gamepad_event;
        if (const auto* connected = std::get_if<GamepadConnected>(&*event)) {
            gamepad_event = *connected;
        } else if (const auto* changed = std::get_if<GamepadButtonChanged>(&*event)) {
            gamepad_event = *changed;
        } else if (const auto* moved = std::get_if<GamepadAxisMoved>(&*event)) {
            if (moved->axis != SDL_GAMEPAD_AXIS_LEFT_TRIGGER && moved->axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                gamepad_event = *moved;
            }
        }

        if (gamepad_event && std::ranges::contains(watched, gamepad_of(*gamepad_event))) {
            happened.push_back(*gamepad_event);
        }
    }

    return happened;
}

// The most gamepads a test plugs in, past the machine's own.
constexpr std::size_t GAMEPADS_NEEDED = 3;

// Whether the gamepads hold SDL's gamepad subsystem.
bool gamepads_held() { return SDL_WasInit(SDL_INIT_GAMEPAD) != 0; }

// The machine's own gamepads connect first, in the lowest slots; the first slot
// after them is the first a test's gamepad gets.
std::uint8_t first_free_slot(Gamepads& gamepads) {
    std::size_t first = 0;
    while (auto event = poll_event(gamepads)) {
        if (const auto* connected = std::get_if<GamepadConnected>(&*event);
            connected != nullptr && connected->connected) {
            ++first;
        }
    }

    if (first + GAMEPADS_NEEDED > Gamepads::SLOTS) {
        SKIP("the machine's own gamepads take the slots the test needs");
    }

    return static_cast<std::uint8_t>(first);
}

}  // namespace

TEST_CASE("a gamepad polls in the lowest free slot, with its buttons and its axes", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    const std::uint8_t slot = first_free_slot(gamepads);
    const auto next = static_cast<std::uint8_t>(slot + 1);
    const std::vector<std::uint8_t> watched{slot, next};

    VirtualGamepad first;
    CHECK(polled(gamepads, watched) == Polled{GamepadConnected{.gamepad = slot, .connected = true}});

    first.press(SDL_GAMEPAD_BUTTON_SOUTH, true);
    first.press(SDL_GAMEPAD_BUTTON_SOUTH, false);
    first.move(SDL_GAMEPAD_AXIS_LEFTY, 20000);
    CHECK(polled(gamepads, watched) ==
          Polled{GamepadButtonChanged{.gamepad = slot, .button = SDL_GAMEPAD_BUTTON_SOUTH, .down = true},
                 GamepadButtonChanged{.gamepad = slot, .button = SDL_GAMEPAD_BUTTON_SOUTH, .down = false},
                 GamepadAxisMoved{.gamepad = slot, .axis = SDL_GAMEPAD_AXIS_LEFTY, .value = 20000}});

    VirtualGamepad second;
    CHECK(polled(gamepads, watched) == Polled{GamepadConnected{.gamepad = next, .connected = true}});
    second.press(SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
    CHECK(polled(gamepads, watched) ==
          Polled{GamepadButtonChanged{.gamepad = next, .button = SDL_GAMEPAD_BUTTON_DPAD_LEFT, .down = true}});

    // SDL centres the stick as the gamepad goes, and its slot is free again, for
    // the next gamepad.
    first.detach();
    CHECK(polled(gamepads, watched) ==
          Polled{GamepadAxisMoved{.gamepad = slot, .axis = SDL_GAMEPAD_AXIS_LEFTY, .value = 0},
                 GamepadConnected{.gamepad = slot, .connected = false}});
    VirtualGamepad third;
    CHECK(polled(gamepads, watched) == Polled{GamepadConnected{.gamepad = slot, .connected = true}});
}

TEST_CASE("every button and axis a gamepad has polls as SDL names it", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    const std::uint8_t slot = first_free_slot(gamepads);
    VirtualGamepad gamepad;
    CHECK(polled(gamepads, {slot}).size() == 1);

    // The paddles, the touchpad and the extra buttons too: the game and the
    // interface each take the ones they have a use for. One gamepad takes them
    // all, each held down after the last.
    for (int each = 0; each < static_cast<int>(SDL_GAMEPAD_BUTTON_COUNT); ++each) {
        const auto button = static_cast<SDL_GamepadButton>(each);
        CAPTURE(button);
        gamepad.press(button, true);
        CHECK(polled(gamepads, {slot}) ==
              Polled{GamepadButtonChanged{.gamepad = slot, .button = button, .down = true}});
    }

    for (const SDL_GamepadAxis axis :
         {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY}) {
        CAPTURE(axis);
        gamepad.move(axis, -12345);
        CHECK(polled(gamepads, {slot}) == Polled{GamepadAxisMoved{.gamepad = slot, .axis = axis, .value = -12345}});
        // Only a change polls.
        gamepad.move(axis, -12345);
        CHECK(polled(gamepads, {slot}).empty());
    }
}

TEST_CASE("without the gamepads, polling skips their events", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    VirtualGamepad gamepad;
    gamepad.press(SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK_FALSE(poll_event().has_value());
}

TEST_CASE("after a wait, polling reads the gamepads again", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    while (poll_event(gamepads).has_value()) {
    }

    // Queued before the wait, so the test never sleeps.
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    REQUIRE(wait_event(gamepads).has_value());
    // The wait turns this off; with it off, polling leaves the gamepads unread.
    // Unset, it's on, as SDL takes it.
    CHECK(SDL_GetHintBoolean(SDL_HINT_AUTO_UPDATE_JOYSTICKS, true));
}

TEST_CASE("gamepads moved keep their gamepads, and the subsystem once", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    const std::uint8_t slot = first_free_slot(gamepads);
    VirtualGamepad gamepad;
    CHECK(polled(gamepads, {slot}).size() == 1);

    {
        Gamepads moved(std::move(gamepads));
        gamepad.press(SDL_GAMEPAD_BUTTON_EAST, true);
        CHECK(polled(moved, {slot}) ==
              Polled{GamepadButtonChanged{.gamepad = slot, .button = SDL_GAMEPAD_BUTTON_EAST, .down = true}});
        // What polls through the moved-from gamepads is no gamepad event.
        gamepad.press(SDL_GAMEPAD_BUTTON_EAST, false);
        // NOLINTNEXTLINE(bugprone-use-after-move): what a moved-from Gamepads does is the point.
        CHECK(polled(gamepads, {slot}).empty());
    }

    // The moved gamepads let go of the subsystem; the moved-from ones held none.
    CHECK_FALSE(gamepads_held());
}

TEST_CASE("a gamepad with no slot left stays closed", "[gamepads]") {
    Gamepads gamepads;
    if (!gamepads_held()) {
        SKIP("no gamepad subsystem");
    }

    const std::uint8_t first = first_free_slot(gamepads);
    std::vector<std::uint8_t> watched;
    watched.reserve(Gamepads::SLOTS - first);
    std::vector<std::unique_ptr<VirtualGamepad>> plugged;
    plugged.reserve(Gamepads::SLOTS - first);
    for (std::size_t slot = first; slot < Gamepads::SLOTS; ++slot) {
        watched.push_back(static_cast<std::uint8_t>(slot));
        plugged.push_back(std::make_unique<VirtualGamepad>());
    }

    CHECK(polled(gamepads, watched).size() == Gamepads::SLOTS - first);
    VirtualGamepad ninth;
    ninth.press(SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(polled(gamepads, watched).empty());
}
