// SPDX-License-Identifier: GPL-3.0-or-later
// A gamepad from SDL's virtual joystick driver, for the tests of the app's
// gamepads: every button and axis SDL's gamepads have, in SDL's order, set by the
// test. Only for test executables that link SDL.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>

#include <memory>

namespace wh::test {

class VirtualGamepad {
public:
    VirtualGamepad() {
        REQUIRE(subsystem_.held);
        SDL_VirtualJoystickDesc description;
        SDL_INIT_INTERFACE(&description);
        description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        description.naxes = SDL_GAMEPAD_AXIS_COUNT;
        description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        description.name = "wormhead test gamepad";
        attached_.id = SDL_AttachVirtualJoystick(&description);
        REQUIRE(attached_.id != 0);
        joystick_.reset(SDL_OpenJoystick(attached_.id));
        REQUIRE(joystick_ != nullptr);
    }

    VirtualGamepad(const VirtualGamepad&) = delete;
    VirtualGamepad& operator=(const VirtualGamepad&) = delete;
    VirtualGamepad(VirtualGamepad&&) = delete;
    VirtualGamepad& operator=(VirtualGamepad&&) = delete;
    ~VirtualGamepad() = default;

    void press(SDL_GamepadButton button, bool down) {
        REQUIRE(SDL_SetJoystickVirtualButton(joystick_.get(), static_cast<int>(button), down));
        SDL_UpdateJoysticks();
    }

    void move(SDL_GamepadAxis axis, Sint16 value) {
        REQUIRE(SDL_SetJoystickVirtualAxis(joystick_.get(), static_cast<int>(axis), value));
        SDL_UpdateJoysticks();
    }

    // As when it's unplugged.
    void detach() {
        joystick_.reset();
        attached_.detach();
    }

private:
    // Each part lets go of itself, so a check failing in the constructor
    // leaves nothing held. The gamepad holds the joystick subsystem itself, so
    // the gamepad goes before it does whatever the test holds.
    struct Subsystem {
        bool held = SDL_InitSubSystem(SDL_INIT_JOYSTICK);

        Subsystem() = default;
        Subsystem(const Subsystem&) = delete;
        Subsystem& operator=(const Subsystem&) = delete;
        Subsystem(Subsystem&&) = delete;
        Subsystem& operator=(Subsystem&&) = delete;

        ~Subsystem() {
            if (held) {
                SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
            }
        }
    };

    struct Attached {
        SDL_JoystickID id = 0;

        Attached() = default;
        Attached(const Attached&) = delete;
        Attached& operator=(const Attached&) = delete;
        Attached(Attached&&) = delete;
        Attached& operator=(Attached&&) = delete;

        ~Attached() { detach(); }

        void detach() {
            if (id != 0) {
                SDL_DetachVirtualJoystick(id);
                id = 0;
            }
        }
    };

    struct CloseJoystick {
        void operator()(SDL_Joystick* joystick) const { SDL_CloseJoystick(joystick); }
    };

    Subsystem subsystem_;
    Attached attached_;
    std::unique_ptr<SDL_Joystick, CloseJoystick> joystick_;
};

}  // namespace wh::test
