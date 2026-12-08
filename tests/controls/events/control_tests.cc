// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/events/control.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <set>

using namespace wh::controls;

TEST_CASE("every control has its own index below control_count") {
    std::set<std::size_t> seen;

    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        seen.insert(Control(static_cast<Key>(key)).index());
    }

    for (std::size_t button = 0; button < MOUSE_BUTTON_COUNT; ++button) {
        seen.insert(Control(static_cast<MouseButton>(button)).index());
    }

    for (std::size_t button = 0; button < GAMEPAD_BUTTON_COUNT; ++button) {
        seen.insert(Control(static_cast<GamepadButton>(button)).index());
    }

    for (std::size_t axis = 0; axis < GAMEPAD_AXIS_COUNT; ++axis) {
        seen.insert(Control::axis(static_cast<GamepadAxis>(axis), false).index());
        seen.insert(Control::axis(static_cast<GamepadAxis>(axis), true).index());
    }

    CHECK(seen.size() == CONTROL_COUNT);
    CHECK(*seen.rbegin() == CONTROL_COUNT - 1);
}

TEST_CASE("a control knows its kind and code") {
    const Control key = Key::SPACE;
    CHECK(key.kind() == ControlKind::KEY);
    CHECK(key.is_key());
    CHECK(key.key() == Key::SPACE);
    const Control mouse = MouseButton::RIGHT;
    CHECK(mouse.kind() == ControlKind::MOUSE_BUTTON);
    CHECK_FALSE(mouse.is_key());
    CHECK(mouse.code() == 1);
    const Control button = GamepadButton::NORTH;
    CHECK(button.kind() == ControlKind::GAMEPAD_BUTTON);
    CHECK(Control::axis(GamepadAxis::RIGHT_Y, false).kind() == ControlKind::GAMEPAD_AXIS_NEGATIVE);
    CHECK(Control::axis(GamepadAxis::RIGHT_Y, true).kind() == ControlKind::GAMEPAD_AXIS_POSITIVE);
    CHECK(Control::axis(GamepadAxis::RIGHT_Y, true).code() == 3);
    CHECK(Control() == Control(Key::NONE));
    CHECK(Control(Key::A) != Control(MouseButton::LEFT));
}
