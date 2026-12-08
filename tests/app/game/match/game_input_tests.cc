// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/events/wheel_event.hh>
#include <wh/game/match/game_input.hh>
#include <wh/sdl/input/events.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <cstdint>
#include <optional>
#include <utility>

using wh::controls::Control;
using wh::controls::Devices;
using wh::controls::GamepadAxis;
using wh::controls::GamepadButton;
using wh::controls::Key;
using wh::controls::MouseButton;
using wh::controls::PointerMotion;
using wh::controls::WheelEvent;
using wh::game::GameInput;
using wh::sdl::GamepadAxisMoved;
using wh::sdl::GamepadButtonChanged;
using wh::sdl::GamepadConnected;
using wh::sdl::KeyChanged;
using wh::sdl::Modifiers;
using wh::sdl::MouseButtonChanged;
using wh::sdl::MouseLeft;
using wh::sdl::MouseMoved;
using wh::sdl::MouseWheel;
using wh::sdl::TextTyped;

namespace {

KeyChanged key_a(bool down, bool repeat) {
    return {.key = SDL_SCANCODE_A, .layout_key = SDLK_A, .down = down, .repeat = repeat};
}

}  // namespace

TEST_CASE("a key's press and release reach the devices", "[game]") {
    GameInput input;
    input.apply(key_a(true, false));
    CHECK(input.devices().down(Key::A));
    CHECK(input.devices().presses(Key::A) == 1);

    input.apply(key_a(false, false));
    CHECK_FALSE(input.devices().down(Key::A));
}

TEST_CASE("a key goes by where it is on the keyboard, not what the layout names", "[game]") {
    // AZERTY's A is where QWERTY has Q.
    GameInput input;
    input.apply(KeyChanged{.key = SDL_SCANCODE_Q, .layout_key = SDLK_A, .down = true});
    CHECK(input.devices().down(Key::Q));
    CHECK_FALSE(input.devices().down(Key::A));
}

TEST_CASE("a key past the ones the game names reaches nothing", "[game]") {
    GameInput input;
    input.apply(KeyChanged{.key = SDL_SCANCODE_SOFTLEFT, .layout_key = SDLK_SOFTLEFT, .down = true});
    // Its number, 0x11F, cut to a byte would be 2's.
    CHECK_FALSE(input.devices().down(Key::DIGIT_2));
}

TEST_CASE("a held key's repeat is a stroke, not a press", "[game]") {
    GameInput input;
    input.apply(key_a(true, false));
    input.apply(key_a(true, true));
    CHECK(input.devices().down(Key::A));
    CHECK(input.devices().presses(Key::A) == 1);
    CHECK(input.devices().strokes(Key::A) == 2);
}

TEST_CASE("typed text is a character for each code point", "[game]") {
    GameInput input;
    // z and U+0142, the Polish l with a stroke.
    input.apply(TextTyped{.text = "z\xC5\x82"});

    Devices devices = input.devices();
    CHECK(devices.next_character() == U'z');
    CHECK(devices.next_character() == U'\u0142');
    CHECK_FALSE(devices.next_character().has_value());
}

TEST_CASE("either Return types a carriage return as it goes down, and its release none", "[game]") {
    GameInput input;
    input.apply(KeyChanged{.key = SDL_SCANCODE_RETURN, .layout_key = SDLK_RETURN, .down = true});
    input.apply(KeyChanged{.key = SDL_SCANCODE_RETURN, .layout_key = SDLK_RETURN, .down = true, .repeat = true});
    input.apply(KeyChanged{.key = SDL_SCANCODE_RETURN, .layout_key = SDLK_RETURN, .down = false});
    input.apply(KeyChanged{.key = SDL_SCANCODE_KP_ENTER, .layout_key = SDLK_KP_ENTER, .down = true});
    input.apply(key_a(true, false));

    Devices devices = input.devices();
    CHECK(devices.next_character() == U'\r');
    CHECK(devices.next_character() == U'\r');
    CHECK(devices.next_character() == U'\r');
    CHECK_FALSE(devices.next_character().has_value());
}

TEST_CASE("a lock light's change reaches the devices with the next key", "[game]") {
    GameInput input;
    CHECK_FALSE(input.devices().lock_on(Key::CAPS_LOCK));

    input.apply(KeyChanged{.key = SDL_SCANCODE_CAPSLOCK,
                           .layout_key = SDLK_CAPSLOCK,
                           .down = true,
                           .modifiers = Modifiers{.caps_lock = true}});
    CHECK(input.devices().lock_on(Key::CAPS_LOCK));

    input.apply(key_a(true, false));
    CHECK_FALSE(input.devices().lock_on(Key::CAPS_LOCK));
}

TEST_CASE("a window shortcut's key still reaches the devices", "[game]") {
    // Pause is the screenshot, Alt+Pause the map capture, Shift+Pause the
    // palette reset.
    const auto [held, keycode] =
        GENERATE(std::pair(SDL_SCANCODE_UNKNOWN, SDLK_UNKNOWN), std::pair(SDL_SCANCODE_LALT, SDLK_LALT),
                 std::pair(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT));
    GameInput input;
    if (held != SDL_SCANCODE_UNKNOWN) {
        input.apply(KeyChanged{.key = held, .layout_key = keycode, .down = true});
    }

    input.apply(KeyChanged{.key = SDL_SCANCODE_PAUSE, .layout_key = SDLK_PAUSE, .down = true});
    CHECK(input.devices().down(Key::PAUSE));
    CHECK(input.devices().presses(Key::PAUSE) == 1);
}

TEST_CASE("a mouse button's press and release reach the devices", "[game]") {
    const auto [number, button] =
        GENERATE(std::pair(SDL_BUTTON_LEFT, MouseButton::LEFT), std::pair(SDL_BUTTON_MIDDLE, MouseButton::MIDDLE),
                 std::pair(SDL_BUTTON_RIGHT, MouseButton::RIGHT), std::pair(SDL_BUTTON_X1, MouseButton::BACK),
                 std::pair(SDL_BUTTON_X2, MouseButton::FORWARD));
    CAPTURE(number);
    const auto sdl_button = static_cast<std::uint8_t>(number);
    GameInput input;
    input.apply(MouseButtonChanged{.button = sdl_button, .down = true});
    CHECK(input.devices().down(button));
    CHECK(input.devices().presses(button) == 1);

    input.apply(MouseButtonChanged{.button = sdl_button, .down = false});
    CHECK_FALSE(input.devices().down(button));
}

TEST_CASE("a mouse's extra buttons reach nothing", "[game]") {
    constexpr std::uint8_t PAST_X2 = SDL_BUTTON_X2 + 1;
    GameInput input;
    input.apply(MouseButtonChanged{.button = PAST_X2, .down = true});
    for (const MouseButton button :
         {MouseButton::LEFT, MouseButton::RIGHT, MouseButton::MIDDLE, MouseButton::BACK, MouseButton::FORWARD}) {
        CHECK_FALSE(input.devices().down(button));
    }
}

TEST_CASE("two half-pixel moves are one pixel", "[game]") {
    GameInput input;
    input.apply(MouseMoved{.dx = 0.5F, .dy = -0.5F});
    CHECK(input.devices().motion() == PointerMotion{});

    input.apply(MouseMoved{.dx = 0.5F, .dy = -0.5F});
    CHECK(input.devices().motion() == PointerMotion{.dx = 1, .dy = -1});
}

TEST_CASE("the wheel adds whole notches", "[game]") {
    GameInput input;
    input.apply(MouseWheel{.y = 1.5F, .notches_y = 1});
    input.apply(MouseWheel{.x = -1.0F, .y = 1.5F, .notches_x = -1, .notches_y = 2});

    Devices devices = input.devices();
    CHECK(devices.take_wheel() == WheelEvent{.x = -1, .y = 3});
}

TEST_CASE("a wheel turn short of a notch adds nothing", "[game]") {
    GameInput input;
    input.apply(MouseWheel{.y = 0.5F});

    Devices devices = input.devices();
    CHECK(devices.take_wheel() == WheelEvent{});
}

TEST_CASE("the moves, the wheel and the text no match read are dropped, and the keys held kept", "[game]") {
    GameInput input;
    input.apply(MouseMoved{.dx = 3.5F, .dy = -2.5F});
    input.apply(MouseWheel{.y = 1.0F, .notches_y = 1});
    input.apply(TextTyped{.text = "ab"});
    input.apply(key_a(true, false));

    input.drop_unread();
    CHECK(input.devices().motion() == PointerMotion{});
    Devices devices = input.devices();
    CHECK(devices.take_wheel() == WheelEvent{});
    CHECK_FALSE(devices.next_character().has_value());
    CHECK(devices.down(Key::A));

    // The half pixel carried went with them.
    input.apply(MouseMoved{.dx = 0.5F, .dy = -0.5F});
    CHECK(input.devices().motion() == PointerMotion{});
}

TEST_CASE("the pointer leaving the window leaves its buttons as they were", "[game]") {
    GameInput input;
    input.apply(MouseButtonChanged{.button = SDL_BUTTON_LEFT, .down = true});
    input.apply(MouseLeft{});
    CHECK(input.devices().down(MouseButton::LEFT));
    CHECK(input.devices().motion() == PointerMotion{});
}

TEST_CASE("each gamepad button reaches the devices by the game's name for it", "[game]") {
    const auto [pressed, button] = GENERATE(std::pair(SDL_GAMEPAD_BUTTON_SOUTH, GamepadButton::SOUTH),
                                            std::pair(SDL_GAMEPAD_BUTTON_EAST, GamepadButton::EAST),
                                            std::pair(SDL_GAMEPAD_BUTTON_WEST, GamepadButton::WEST),
                                            std::pair(SDL_GAMEPAD_BUTTON_NORTH, GamepadButton::NORTH),
                                            std::pair(SDL_GAMEPAD_BUTTON_BACK, GamepadButton::BACK),
                                            std::pair(SDL_GAMEPAD_BUTTON_GUIDE, GamepadButton::GUIDE),
                                            std::pair(SDL_GAMEPAD_BUTTON_START, GamepadButton::START),
                                            std::pair(SDL_GAMEPAD_BUTTON_LEFT_STICK, GamepadButton::LEFT_STICK),
                                            std::pair(SDL_GAMEPAD_BUTTON_RIGHT_STICK, GamepadButton::RIGHT_STICK),
                                            std::pair(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, GamepadButton::LEFT_SHOULDER),
                                            std::pair(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, GamepadButton::RIGHT_SHOULDER),
                                            std::pair(SDL_GAMEPAD_BUTTON_DPAD_UP, GamepadButton::DPAD_UP),
                                            std::pair(SDL_GAMEPAD_BUTTON_DPAD_DOWN, GamepadButton::DPAD_DOWN),
                                            std::pair(SDL_GAMEPAD_BUTTON_DPAD_LEFT, GamepadButton::DPAD_LEFT),
                                            std::pair(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, GamepadButton::DPAD_RIGHT));
    CAPTURE(pressed);
    GameInput input;
    input.apply(GamepadConnected{.gamepad = 1, .connected = true});
    input.apply(GamepadButtonChanged{.gamepad = 1, .button = pressed, .down = true});
    CHECK(input.devices().down(button));
    CHECK(input.devices().presses(button) == 1);
    input.apply(GamepadButtonChanged{.gamepad = 1, .button = pressed, .down = false});
    CHECK_FALSE(input.devices().down(button));
}

TEST_CASE("each gamepad axis reaches the devices by the game's name for it", "[game]") {
    const auto [moved, axis] = GENERATE(std::pair(SDL_GAMEPAD_AXIS_LEFTX, GamepadAxis::LEFT_X),
                                        std::pair(SDL_GAMEPAD_AXIS_LEFTY, GamepadAxis::LEFT_Y),
                                        std::pair(SDL_GAMEPAD_AXIS_RIGHTX, GamepadAxis::RIGHT_X),
                                        std::pair(SDL_GAMEPAD_AXIS_RIGHTY, GamepadAxis::RIGHT_Y),
                                        std::pair(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, GamepadAxis::LEFT_TRIGGER),
                                        std::pair(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, GamepadAxis::RIGHT_TRIGGER));
    CAPTURE(moved);
    GameInput input;
    input.apply(GamepadAxisMoved{.gamepad = 1, .axis = moved, .value = 20000});
    CHECK(input.devices().axis(axis) == 20000);
}

TEST_CASE("the gamepad buttons the game has no name for reach nothing", "[game]") {
    const SDL_GamepadButton pressed =
        GENERATE(SDL_GAMEPAD_BUTTON_MISC1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_TOUCHPAD);
    CAPTURE(pressed);
    GameInput input;
    input.apply(GamepadButtonChanged{.gamepad = 0, .button = pressed, .down = true});
    CHECK_FALSE(input.devices().down(GamepadButton::SOUTH));
}

TEST_CASE("an axis the game has no name for reaches nothing", "[game]") {
    GameInput input;
    input.apply(GamepadAxisMoved{.gamepad = 0, .axis = SDL_GAMEPAD_AXIS_INVALID, .value = 20000});
    CHECK(input.devices().axis(GamepadAxis::LEFT_X) == 0);
}

TEST_CASE("a removed gamepad lets go of what it held", "[game]") {
    GameInput input;
    input.apply(GamepadButtonChanged{.gamepad = 0, .button = SDL_GAMEPAD_BUTTON_EAST, .down = true});
    input.apply(GamepadAxisMoved{.gamepad = 0, .axis = SDL_GAMEPAD_AXIS_RIGHTY, .value = 30000});
    input.apply(GamepadConnected{.gamepad = 0, .connected = false});
    CHECK_FALSE(input.devices().down(GamepadButton::EAST));
    CHECK(input.devices().axis(GamepadAxis::RIGHT_Y) == 0);
}

TEST_CASE("a key's press is the control a binding names, and its release and repeat none", "[game]") {
    CHECK(GameInput::pressed(key_a(true, false)) == Control(Key::A));
    CHECK(GameInput::pressed(key_a(true, true)) == std::nullopt);
    CHECK(GameInput::pressed(key_a(false, false)) == std::nullopt);
    CHECK(GameInput::pressed(KeyChanged{.key = static_cast<SDL_Scancode>(wh::controls::KEY_COUNT), .down = true}) ==
          std::nullopt);
}

TEST_CASE("a key's release is the control a binding names, and its press none", "[game]") {
    CHECK(GameInput::released(key_a(false, false)) == Control(Key::A));
    CHECK(GameInput::released(key_a(true, false)) == std::nullopt);
    CHECK(GameInput::released(KeyChanged{.key = static_cast<SDL_Scancode>(wh::controls::KEY_COUNT)}) == std::nullopt);
}

TEST_CASE("a mouse button's press is the control a binding names, and its release none", "[game]") {
    constexpr auto RIGHT = static_cast<std::uint8_t>(SDL_BUTTON_RIGHT);
    constexpr std::uint8_t PAST_X2 = SDL_BUTTON_X2 + 1;
    CHECK(GameInput::pressed(MouseButtonChanged{.button = RIGHT, .down = true}) == Control(MouseButton::RIGHT));
    CHECK(GameInput::pressed(MouseButtonChanged{.button = RIGHT, .down = false}) == std::nullopt);
    CHECK(GameInput::pressed(MouseButtonChanged{.button = PAST_X2, .down = true}) == std::nullopt);
}

TEST_CASE("a gamepad button's press is the control a binding names", "[game]") {
    CHECK(GameInput::pressed(GamepadButtonChanged{.gamepad = 1, .button = SDL_GAMEPAD_BUTTON_NORTH, .down = true}) ==
          Control(GamepadButton::NORTH));
    CHECK(GameInput::pressed(GamepadButtonChanged{.gamepad = 1, .button = SDL_GAMEPAD_BUTTON_NORTH, .down = false}) ==
          std::nullopt);
    CHECK(GameInput::pressed(GamepadButtonChanged{.gamepad = 0, .button = SDL_GAMEPAD_BUTTON_MISC1, .down = true}) ==
          std::nullopt);
}

TEST_CASE("a stick pushed past the threshold is its direction, and short of it none", "[game]") {
    constexpr std::int16_t SHORT = GameInput::STICK_THRESHOLD - 1;
    const auto moved = [](SDL_GamepadAxis axis, std::int16_t value) {
        return GameInput::pressed(GamepadAxisMoved{.gamepad = 0, .axis = axis, .value = value});
    };

    CHECK(moved(SDL_GAMEPAD_AXIS_LEFTX, GameInput::STICK_THRESHOLD) == Control::axis(GamepadAxis::LEFT_X, true));
    CHECK(moved(SDL_GAMEPAD_AXIS_LEFTY, -GameInput::STICK_THRESHOLD) == Control::axis(GamepadAxis::LEFT_Y, false));
    CHECK(moved(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SHORT) == std::nullopt);
    CHECK(moved(SDL_GAMEPAD_AXIS_LEFTX, -SHORT) == std::nullopt);
    CHECK(moved(SDL_GAMEPAD_AXIS_INVALID, GameInput::STICK_THRESHOLD) == std::nullopt);
}

TEST_CASE("an axis moved is the stick's or the trigger's wh-controls names, at rest too", "[game]") {
    const auto axis = [](SDL_GamepadAxis moved) {
        return GameInput::axis_of(GamepadAxisMoved{.gamepad = 0, .axis = moved, .value = 0});
    };

    CHECK(axis(SDL_GAMEPAD_AXIS_LEFTX) == GamepadAxis::LEFT_X);
    CHECK(axis(SDL_GAMEPAD_AXIS_RIGHTY) == GamepadAxis::RIGHT_Y);
    CHECK(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) == GamepadAxis::LEFT_TRIGGER);
    CHECK(axis(SDL_GAMEPAD_AXIS_INVALID) == std::nullopt);
}
