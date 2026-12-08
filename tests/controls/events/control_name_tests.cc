// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/events/control_name.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using namespace wh::controls;

namespace {

std::vector<Control> every_control() {
    std::vector<Control> controls;
    controls.reserve(CONTROL_COUNT);

    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        controls.emplace_back(static_cast<Key>(key));
    }

    for (std::size_t button = 0; button < MOUSE_BUTTON_COUNT; ++button) {
        controls.emplace_back(static_cast<MouseButton>(button));
    }

    for (std::size_t button = 0; button < GAMEPAD_BUTTON_COUNT; ++button) {
        controls.emplace_back(static_cast<GamepadButton>(button));
    }

    for (std::size_t axis = 0; axis < GAMEPAD_AXIS_COUNT; ++axis) {
        controls.push_back(Control::axis(static_cast<GamepadAxis>(axis), false));
        controls.push_back(Control::axis(static_cast<GamepadAxis>(axis), true));
    }

    return controls;
}

}  // namespace

TEST_CASE("controls are named by position, device and direction") {
    CHECK(control_name(Key::LEFT) == "Left");
    CHECK(control_name(Key::GRAVE) == "Grave");
    CHECK(control_name(Key::LEFT_SHIFT) == "LeftShift");
    CHECK(control_name(Key::DIGIT_1) == "Digit1");
    CHECK(control_name(Key::KP_ENTER) == "KpEnter");
    CHECK(control_name(static_cast<Key>(0xE8)) == "Key#E8");
    CHECK(control_name(MouseButton::FORWARD) == "Mouse.Forward");
    CHECK(control_name(GamepadButton::DPAD_LEFT) == "Gamepad.DpadLeft");
    CHECK(control_name(Control::axis(GamepadAxis::LEFT_X, false)) == "Gamepad.LeftX-");
    CHECK(control_name(Control::axis(GamepadAxis::RIGHT_TRIGGER, true)) == "Gamepad.RightTrigger+");
}

TEST_CASE("every control's name reads back as the control") {
    for (const Control control : every_control()) {
        CHECK(control_named(control_name(control)) == control);
    }
}

TEST_CASE("control names are read in any case, and keys by their number") {
    CHECK(control_named("leftshift") == Control(Key::LEFT_SHIFT));
    CHECK(control_named("MOUSE.MIDDLE") == Control(MouseButton::MIDDLE));
    CHECK(control_named("gamepad.south") == Control(GamepadButton::SOUTH));
    CHECK(control_named("GAMEPAD.lefty+") == Control::axis(GamepadAxis::LEFT_Y, true));
    CHECK(control_named("Key#04") == Control(Key::A));
    CHECK(control_named("key#e8") == Control(static_cast<Key>(0xE8)));
}

TEST_CASE("a name no control has reads as nothing") {
    for (const char* name :
         {"", "Nothing", "Mouse.", "Mouse.Up", "Gamepad.", "Gamepad.LeftX", "Gamepad.LeftX*", "Gamepad.FooX+", "Key#",
          "Key#1", "Key#123", "Key#ZZ", "Key#1G", "Key#+1", "Lef", "LeftShiftt"}) {
        CHECK_FALSE(control_named(name).has_value());
    }
}
