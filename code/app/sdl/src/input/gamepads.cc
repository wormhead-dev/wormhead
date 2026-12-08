// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/gamepads.hh>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace wh::sdl {

namespace {

struct CloseGamepad {
    void operator()(SDL_Gamepad* gamepad) const { SDL_CloseGamepad(gamepad); }
};

using Gamepad = std::unique_ptr<SDL_Gamepad, CloseGamepad>;

}  // namespace

// SDL numbers a joystick from 1, so 0 is a free slot.
struct Gamepads::Slots {
    std::array<SDL_JoystickID, SLOTS> ids{};
    std::array<Gamepad, SLOTS> gamepads;
    // Each gamepad's axes as the last events left them, at rest when it connects.
    std::array<std::array<Sint16, SDL_GAMEPAD_AXIS_COUNT>, SLOTS> axes{};

    [[nodiscard]] std::optional<std::uint8_t> slot_of(SDL_JoystickID id) const {
        const auto found = std::ranges::find(ids, id);
        if (id == 0 || found == ids.end()) {
            return std::nullopt;
        }

        return static_cast<std::uint8_t>(found - ids.begin());
    }

    std::optional<Event> connect(SDL_JoystickID id) {
        if (slot_of(id)) {
            return std::nullopt;
        }

        const auto free = slot_of_free();
        if (!free) {
            spdlog::warn("no slot left for the gamepad {}", id);
            return std::nullopt;
        }

        Gamepad gamepad(SDL_OpenGamepad(id));
        if (!gamepad) {
            spdlog::warn("SDL can't open the gamepad {}: {}", id, SDL_GetError());
            return std::nullopt;
        }

        const char* name = SDL_GetGamepadName(gamepad.get());
        spdlog::info("gamepad {} connected: {}", *free, name != nullptr ? name : "no name");
        ids.at(*free) = id;
        axes.at(*free) = {};
        gamepads.at(*free) = std::move(gamepad);
        return GamepadConnected{.gamepad = *free, .connected = true};
    }

    std::optional<Event> remove(SDL_JoystickID id) {
        const auto slot = slot_of(id);
        if (!slot) {
            return std::nullopt;
        }

        spdlog::info("gamepad {} removed", *slot);
        ids.at(*slot) = 0;
        gamepads.at(*slot).reset();
        return GamepadConnected{.gamepad = *slot, .connected = false};
    }

private:
    [[nodiscard]] std::optional<std::uint8_t> slot_of_free() const {
        const auto found = std::ranges::find(ids, SDL_JoystickID{0});
        if (found == ids.end()) {
            return std::nullopt;
        }

        return static_cast<std::uint8_t>(found - ids.begin());
    }
};

Gamepads::Gamepads() : slots_(std::make_unique<Slots>()), held_(SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
    if (!held_) {
        spdlog::warn("no gamepads: {}", SDL_GetError());
    }
}

Gamepads::Gamepads(Gamepads&& other) noexcept
    : slots_(std::move(other.slots_))
    , held_(std::exchange(other.held_, false)) {}

Gamepads::~Gamepads() {
    slots_.reset();
    if (held_) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
}

std::optional<Event> Gamepads::gamepad_event(const SDL_Event& event) {
    if (!held_) {
        return std::nullopt;
    }

    Slots& slots = *slots_;
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        return slots.connect(event.gdevice.which);
    case SDL_EVENT_GAMEPAD_REMOVED:
        return slots.remove(event.gdevice.which);
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const auto slot = slots.slot_of(event.gbutton.which);
        if (!slot || event.gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) {
            return std::nullopt;
        }

        return GamepadButtonChanged{.gamepad = *slot,
                                    .button = static_cast<SDL_GamepadButton>(event.gbutton.button),
                                    .down = event.gbutton.down};
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const auto slot = slots.slot_of(event.gaxis.which);
        if (!slot || event.gaxis.axis >= SDL_GAMEPAD_AXIS_COUNT) {
            return std::nullopt;
        }

        Sint16& last = slots.axes.at(*slot).at(event.gaxis.axis);
        if (last == event.gaxis.value) {
            return std::nullopt;
        }

        last = event.gaxis.value;
        return GamepadAxisMoved{
            .gamepad = *slot, .axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis), .value = event.gaxis.value};
    }
    default:
        return std::nullopt;
    }
}

}  // namespace wh::sdl
