// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/devices.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>

using namespace wh::controls;

namespace {

EventOutcome press(Devices& devices, Key key) { return devices.apply(KeyEvent{.key = key, .down = true}); }

EventOutcome lift(Devices& devices, Key key) { return devices.apply(KeyEvent{.key = key, .down = false}); }

Devices not_captured() {
    Devices devices;
    devices.set_window({.captured = false});
    return devices;
}

Devices ending_on_input() {
    Devices devices;
    devices.set_window({.ends_on_input = true});
    return devices;
}

constexpr EventOutcome NOTHING{};
constexpr EventOutcome ENDS{.ends_match = true};

}  // namespace

TEST_CASE("a key's presses count changes to down and its strokes every down event") {
    Devices devices;
    CHECK(press(devices, Key::A) == NOTHING);
    CHECK(devices.down(Key::A));
    CHECK(devices.presses(Key::A) == 1);
    CHECK(devices.strokes(Key::A) == 1);
    press(devices, Key::A);  // the platform's auto-repeat
    CHECK(devices.presses(Key::A) == 1);
    CHECK(devices.strokes(Key::A) == 2);
    CHECK(lift(devices, Key::A) == NOTHING);
    CHECK_FALSE(devices.down(Key::A));
    press(devices, Key::A);
    CHECK(devices.presses(Key::A) == 2);
}

TEST_CASE("a stroke frees a repeating latch, only a release frees one taken once") {
    Devices devices;
    press(devices, Key::A);
    devices.set_latch(Key::A, Latch::REPEATING);
    press(devices, Key::A);
    CHECK(devices.latch(Key::A) == Latch::NONE);
    devices.set_latch(Key::A, Latch::ONCE);
    press(devices, Key::A);
    CHECK(devices.latch(Key::A) == Latch::ONCE);
    lift(devices, Key::A);
    CHECK(devices.latch(Key::A) == Latch::NONE);
    CHECK_FALSE(devices.slot_down(Key::A));
}

TEST_CASE("both Shift keys share one slot, which the last of their events decides") {
    Devices devices;
    press(devices, Key::LEFT_SHIFT);
    press(devices, Key::RIGHT_SHIFT);
    lift(devices, Key::LEFT_SHIFT);
    // WA.exe's table sees an unsided Shift released...
    CHECK_FALSE(devices.slot_down(Key::RIGHT_SHIFT));
    // ...while the right key is still down.
    CHECK(devices.down(Key::RIGHT_SHIFT));
    CHECK(devices.shift());
    press(devices, Key::RIGHT_SHIFT);
    CHECK(devices.slot_down(Key::LEFT_SHIFT));
}

TEST_CASE("the paired keys and the keypad's Enter share their slots") {
    CHECK(Devices::slot(Key::RIGHT_SHIFT) == Devices::slot(Key::LEFT_SHIFT));
    CHECK(Devices::slot(Key::RIGHT_CTRL) == Devices::slot(Key::LEFT_CTRL));
    CHECK(Devices::slot(Key::RIGHT_ALT) == Devices::slot(Key::LEFT_ALT));
    CHECK(Devices::slot(Key::KP_ENTER) == Devices::slot(Key::RETURN));
    CHECK(Devices::slot(Key::RIGHT_GUI) != Devices::slot(Key::LEFT_GUI));
    CHECK(Devices::slot(MouseButton::LEFT) == Control(MouseButton::LEFT).index());
}

TEST_CASE("Shift, Ctrl and Alt are either key") {
    Devices devices;
    CHECK_FALSE(devices.shift());
    press(devices, Key::LEFT_SHIFT);
    CHECK(devices.shift());
    CHECK_FALSE(devices.ctrl());
    CHECK_FALSE(devices.alt());
    press(devices, Key::RIGHT_CTRL);
    press(devices, Key::RIGHT_ALT);
    CHECK(devices.ctrl());
    CHECK(devices.alt());
    lift(devices, Key::RIGHT_CTRL);
    press(devices, Key::LEFT_CTRL);
    lift(devices, Key::RIGHT_ALT);
    press(devices, Key::LEFT_ALT);
    CHECK(devices.ctrl());
    CHECK(devices.alt());
}

TEST_CASE("without the cursor keys go to the system only") {
    Devices devices = not_captured();
    CHECK(press(devices, Key::A) == NOTHING);
    CHECK_FALSE(devices.down(Key::A));
    CHECK(devices.system_down(Key::A));
    CHECK(lift(devices, Key::A) == NOTHING);
    CHECK_FALSE(devices.system_down(Key::A));
}

TEST_CASE("while any input ends the match a key ends it and is not taken") {
    Devices devices = ending_on_input();
    CHECK(press(devices, Key::A) == ENDS);
    CHECK_FALSE(devices.down(Key::A));
    CHECK(lift(devices, Key::A) == ENDS);
    CHECK(devices.apply(TextEvent{.code_point = 'a'}) == ENDS);
    CHECK(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}) == ENDS);
    CHECK(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = false}) == ENDS);
    CHECK(devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = true}) == ENDS);
    CHECK(devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = 100}) == NOTHING);
    CHECK(devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = -30000}) == ENDS);
    CHECK(devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = 30000}) == ENDS);
    CHECK_FALSE(devices.down(GamepadButton::SOUTH));
    CHECK_FALSE(devices.down(Control::axis(GamepadAxis::LEFT_X, true)));
}

TEST_CASE("Pause asks for a screenshot, Shift+Pause the palette, Alt+Pause the map, and is taken") {
    Devices devices;
    CHECK(press(devices, Key::PAUSE) == EventOutcome{.request = WindowRequest::SCREENSHOT});
    CHECK(devices.down(Key::PAUSE));
    lift(devices, Key::PAUSE);
    press(devices, Key::LEFT_ALT);
    CHECK(press(devices, Key::PAUSE) == EventOutcome{.request = WindowRequest::MAP_CAPTURE});
    lift(devices, Key::PAUSE);
    press(devices, Key::RIGHT_SHIFT);
    CHECK(press(devices, Key::PAUSE) == EventOutcome{.request = WindowRequest::PALETTE_RESET});

    Devices ending = ending_on_input();
    CHECK(press(ending, Key::PAUSE) == EventOutcome{.request = WindowRequest::SCREENSHOT, .ends_match = true});
}

TEST_CASE("Ctrl+G grabs the cursor where allowed, without reaching the match") {
    Devices devices;
    devices.set_window({.cursor_grab_allowed = true});
    press(devices, Key::LEFT_CTRL);
    CHECK(press(devices, Key::G) == EventOutcome{.request = WindowRequest::CURSOR_GRAB});
    CHECK_FALSE(devices.down(Key::G));
    press(devices, Key::LEFT_ALT);
    CHECK(press(devices, Key::G) == NOTHING);
    CHECK(devices.down(Key::G));
    lift(devices, Key::G);
    lift(devices, Key::LEFT_ALT);
    press(devices, Key::LEFT_SHIFT);
    CHECK(press(devices, Key::G) == NOTHING);
    lift(devices, Key::G);
    lift(devices, Key::LEFT_SHIFT);
    lift(devices, Key::LEFT_CTRL);
    CHECK(press(devices, Key::G) == NOTHING);

    Devices denied;
    press(denied, Key::LEFT_CTRL);
    CHECK(press(denied, Key::G) == NOTHING);
    CHECK(denied.down(Key::G));
}

TEST_CASE("Alt+F4 ends the match unless Ctrl is down") {
    Devices devices;
    CHECK(press(devices, Key::F4) == NOTHING);
    lift(devices, Key::F4);
    press(devices, Key::RIGHT_ALT);
    CHECK(press(devices, Key::F4) == ENDS);
    CHECK_FALSE(devices.down(Key::F4));
    press(devices, Key::LEFT_CTRL);
    CHECK(press(devices, Key::F4) == NOTHING);
    CHECK(devices.down(Key::F4));
}

TEST_CASE("without the window's shortcuts those keys reach the match") {
    Devices devices;
    devices.set_window({.cursor_grab_allowed = true, .shortcuts = false});
    press(devices, Key::LEFT_ALT);
    CHECK(press(devices, Key::F4) == NOTHING);
    CHECK(devices.down(Key::F4));
    CHECK(press(devices, Key::PAUSE) == NOTHING);
    CHECK(devices.window().shortcuts == false);
}

TEST_CASE("a Scroll Lock press records whether Ctrl was down") {
    Devices devices;
    press(devices, Key::SCROLL_LOCK);
    CHECK_FALSE(devices.scroll_lock_with_ctrl());
    lift(devices, Key::SCROLL_LOCK);
    press(devices, Key::RIGHT_CTRL);
    press(devices, Key::SCROLL_LOCK);
    CHECK(devices.scroll_lock_with_ctrl());
    lift(devices, Key::SCROLL_LOCK);
    CHECK(devices.scroll_lock_with_ctrl());
}

TEST_CASE("the lock keys' lights are what the platform reported") {
    Devices devices;
    devices.apply(LockEvent{.key = Key::CAPS_LOCK, .on = true});
    devices.apply(LockEvent{.key = Key::NUM_LOCK, .on = true});
    devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true});
    devices.apply(LockEvent{.key = Key::A, .on = true});
    CHECK(devices.lock_on(Key::CAPS_LOCK));
    CHECK(devices.lock_on(Key::NUM_LOCK));
    CHECK(devices.lock_on(Key::SCROLL_LOCK));
    CHECK_FALSE(devices.lock_on(Key::A));
    devices.apply(LockEvent{.key = Key::NUM_LOCK, .on = false});
    CHECK_FALSE(devices.lock_on(Key::NUM_LOCK));
}

TEST_CASE("typed characters wait in a ring of 255 in their order") {
    Devices devices;
    CHECK_FALSE(devices.next_character().has_value());
    CHECK(devices.apply(TextEvent{.code_point = 0}) == NOTHING);
    CHECK_FALSE(devices.next_character().has_value());

    for (char32_t character = 1; character <= 300; ++character) {
        devices.apply(TextEvent{.code_point = character});
    }

    for (char32_t character = 1; character <= Devices::TEXT_CAPACITY; ++character) {
        CHECK(devices.next_character() == character);
    }

    CHECK_FALSE(devices.next_character().has_value());
    // The ring goes round, and keeps any code point (here e with an acute).
    constexpr char32_t E_ACUTE = 0xE9;
    devices.apply(TextEvent{.code_point = E_ACUTE});
    CHECK(devices.next_character() == E_ACUTE);

    Devices other = not_captured();
    other.apply(TextEvent{.code_point = 'a'});
    CHECK_FALSE(other.next_character().has_value());
}

TEST_CASE("motion and the wheel add up until taken, with 32-bit wrap") {
    Devices devices;
    devices.apply(PointerMotion{.dx = 3, .dy = -2});
    devices.apply(PointerMotion{.dx = std::numeric_limits<std::int32_t>::max(), .dy = 1});
    devices.apply(WheelEvent{.x = 1, .y = -1});
    devices.apply(WheelEvent{.x = 1, .y = -1});
    CHECK(devices.take_motion() == PointerMotion{.dx = std::numeric_limits<std::int32_t>::min() + 2, .dy = -1});
    CHECK(devices.take_motion() == PointerMotion{});
    CHECK(devices.take_wheel() == WheelEvent{.x = 2, .y = -2});
    CHECK(devices.take_wheel() == WheelEvent{});

    Devices other = not_captured();
    other.apply(PointerMotion{.dx = 3});
    other.apply(WheelEvent{.y = 1});
    CHECK(other.take_motion() == PointerMotion{});
    CHECK(other.take_wheel() == WheelEvent{});
}

TEST_CASE("buttons go down and up; a click without the cursor takes it back") {
    Devices devices;
    CHECK(devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = true}) == NOTHING);
    CHECK(devices.down(MouseButton::RIGHT));
    CHECK(devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = false}) == NOTHING);
    CHECK_FALSE(devices.down(MouseButton::RIGHT));

    // A release still counts without the cursor.
    devices.apply(PointerButtonEvent{.button = MouseButton::MIDDLE, .down = true});
    devices.set_window({.captured = false});
    CHECK(devices.apply(PointerButtonEvent{.button = MouseButton::MIDDLE, .down = false}) == NOTHING);
    CHECK_FALSE(devices.down(MouseButton::MIDDLE));

    Devices outside = not_captured();
    press(outside, Key::LEFT_SHIFT);
    CHECK(outside.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}) ==
          EventOutcome{.request = WindowRequest::CAPTURE_CURSOR});
    CHECK(outside.window().captured);
    CHECK_FALSE(outside.down(MouseButton::LEFT));
    // The keyboard was read back from the system: Shift is down and latched.
    CHECK(outside.slot_down(Key::LEFT_SHIFT));
    CHECK(outside.latch(Key::LEFT_SHIFT) == Latch::REPEATING);
}

TEST_CASE("a gamepad control is down while any gamepad holds it") {
    Devices devices;
    devices.apply(GamepadButtonEvent{.gamepad = 0, .button = GamepadButton::SOUTH, .down = true});
    devices.apply(GamepadButtonEvent{.gamepad = 3, .button = GamepadButton::SOUTH, .down = true});
    CHECK(devices.presses(GamepadButton::SOUTH) == 1);
    devices.apply(GamepadButtonEvent{.gamepad = 0, .button = GamepadButton::SOUTH, .down = false});
    CHECK(devices.down(GamepadButton::SOUTH));
    devices.apply(GamepadEvent{.gamepad = 3, .connected = false});
    CHECK_FALSE(devices.down(GamepadButton::SOUTH));
    devices.apply(GamepadEvent{.gamepad = 3, .connected = true});
    devices.apply(GamepadButtonEvent{.gamepad = Devices::MAX_GAMEPADS, .button = GamepadButton::EAST, .down = true});
    devices.apply(GamepadAxisEvent{.gamepad = Devices::MAX_GAMEPADS, .axis = GamepadAxis::LEFT_X, .value = 30000});
    devices.apply(GamepadEvent{.gamepad = Devices::MAX_GAMEPADS, .connected = false});
    CHECK_FALSE(devices.down(GamepadButton::EAST));
    CHECK_FALSE(devices.down(Control::axis(GamepadAxis::LEFT_X, true)));

    Devices outside = not_captured();
    outside.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = true});
    outside.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = 30000});
    CHECK_FALSE(outside.down(GamepadButton::SOUTH));
    CHECK_FALSE(outside.down(Control::axis(GamepadAxis::LEFT_X, true)));
}

TEST_CASE("a button, gamepad button or axis past the ones the devices know is left alone") {
    Devices devices;
    // Its control's index would be the next kind's first, or past them all.
    CHECK(devices.apply(PointerButtonEvent{.button = static_cast<MouseButton>(MOUSE_BUTTON_COUNT), .down = true}) ==
          NOTHING);
    CHECK_FALSE(devices.down(GamepadButton::SOUTH));
    devices.apply(GamepadButtonEvent{.button = static_cast<GamepadButton>(GAMEPAD_BUTTON_COUNT), .down = true});
    CHECK_FALSE(devices.down(Control::axis(GamepadAxis::LEFT_X, false)));
    devices.apply(GamepadAxisEvent{.axis = static_cast<GamepadAxis>(GAMEPAD_AXIS_COUNT), .value = -30000});
    CHECK_FALSE(devices.down(Control::axis(GamepadAxis::LEFT_X, true)));
    devices.apply(GamepadAxisEvent{.axis = static_cast<GamepadAxis>(GAMEPAD_AXIS_COUNT), .value = 30000});
    CHECK(devices.axis(GamepadAxis::LEFT_X) == 0);

    // Nor does it take the cursor back.
    Devices outside = not_captured();
    CHECK(outside.apply(PointerButtonEvent{.button = static_cast<MouseButton>(0xF0), .down = true}) == NOTHING);
    CHECK_FALSE(outside.window().captured);
}

TEST_CASE("an axis past the threshold presses its direction") {
    Devices devices;
    const Control left = Control::axis(GamepadAxis::LEFT_X, false);
    const Control right = Control::axis(GamepadAxis::LEFT_X, true);
    devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = Devices::AXIS_THRESHOLD - 1});
    CHECK_FALSE(devices.down(right));
    devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = Devices::AXIS_THRESHOLD});
    CHECK(devices.down(right));
    devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = -Devices::AXIS_THRESHOLD});
    CHECK(devices.down(left));
    CHECK_FALSE(devices.down(right));
    devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = -20000});
    CHECK(devices.presses(left) == 1);
    devices.apply(GamepadAxisEvent{.gamepad = 1, .axis = GamepadAxis::RIGHT_TRIGGER, .value = 32767});
    devices.apply(GamepadEvent{.gamepad = 1, .connected = false});
    CHECK_FALSE(devices.down(Control::axis(GamepadAxis::RIGHT_TRIGGER, true)));
}

TEST_CASE("letting go of a slot clears it in the tables and in the system's key state") {
    Devices devices;
    press(devices, Key::LEFT_SHIFT);
    press(devices, Key::RIGHT_SHIFT);
    devices.set_latch(Key::LEFT_SHIFT, Latch::ONCE);
    devices.release_slot(Key::RIGHT_SHIFT);
    CHECK_FALSE(devices.slot_down(Key::LEFT_SHIFT));
    CHECK(devices.latch(Key::LEFT_SHIFT) == Latch::NONE);
    CHECK_FALSE(devices.system_down(Key::LEFT_SHIFT));
    CHECK_FALSE(devices.system_down(Key::RIGHT_SHIFT));
    // The keys are still held.
    CHECK(devices.down(Key::LEFT_SHIFT));

    devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true});
    devices.release_slot(MouseButton::LEFT);
    CHECK_FALSE(devices.slot_down(MouseButton::LEFT));
}

TEST_CASE("a minimised window clears WA.exe's tables and lets go of the cursor; shown again, it reads them back") {
    Devices devices;
    press(devices, Key::A);
    devices.set_latch(Key::A, Latch::ONCE);
    static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
    devices.suspend_display();
    CHECK_FALSE(devices.window().captured);
    CHECK_FALSE(devices.slot_down(Key::A));
    CHECK(devices.latch(Key::A) == Latch::NONE);
    CHECK_FALSE(devices.slot_down(MouseButton::LEFT));
    devices.resume_display();
    CHECK(devices.window().captured);
    CHECK(devices.slot_down(Key::A));
    CHECK(devices.latch(Key::A) == Latch::REPEATING);
    // Where Ctrl+G grabs the cursor it stays the system's.
    devices.set_window({.cursor_grab_allowed = true});
    devices.suspend_display();
    devices.resume_display();
    CHECK_FALSE(devices.window().captured);
}

TEST_CASE("the keyboard read back from the system: held keys down and latched, the rest up") {
    Devices devices = not_captured();
    press(devices, Key::RIGHT_ALT);
    devices.set_window({});
    press(devices, Key::B);
    devices.set_latch(Key::B, Latch::ONCE);
    lift(devices, Key::B);
    devices.set_window({.captured = false});
    press(devices, Key::C);
    lift(devices, Key::RIGHT_ALT);
    press(devices, Key::RIGHT_ALT);
    devices.resync_keyboard();
    CHECK(devices.down(Key::C));
    CHECK(devices.slot_down(Key::LEFT_ALT));
    CHECK(devices.latch(Key::RIGHT_ALT) == Latch::REPEATING);
    CHECK_FALSE(devices.slot_down(Key::B));
    CHECK(devices.latch(Key::B) == Latch::NONE);
    // A read-back key is held, not pressed.
    CHECK(devices.presses(Key::C) == 0);
}

TEST_CASE("a stick's motion adds up with the mouse's, and says so until taken") {
    Devices devices;
    devices.apply(PointerMotion{.dx = 3});
    CHECK_FALSE(devices.steered());
    devices.steer(PointerMotion{.dx = 2, .dy = -1});
    CHECK(devices.steered());
    CHECK(devices.motion() == PointerMotion{.dx = 5, .dy = -1});
    CHECK(devices.take_motion() == PointerMotion{.dx = 5, .dy = -1});
    CHECK_FALSE(devices.steered());
    // Motion that moves nothing is no stick's.
    devices.steer(PointerMotion{});
    CHECK_FALSE(devices.steered());

    Devices other = not_captured();
    other.steer(PointerMotion{.dx = 3});
    CHECK_FALSE(other.steered());
    CHECK(other.take_motion() == PointerMotion{});
}
