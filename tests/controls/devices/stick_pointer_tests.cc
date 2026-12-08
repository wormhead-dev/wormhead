// SPDX-License-Identifier: GPL-3.0-or-later
// A gamepad's stick moving the pointer, as the mouse would.
#include <wh/controls/devices/stick_pointer.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::controls;

namespace {

constexpr std::int64_t SECOND_US = 1'000'000;
constexpr std::int64_t TENTH_US = 100'000;

void push(Devices& devices, GamepadAxis axis, std::int16_t value, std::uint8_t gamepad = 0) {
    devices.apply(GamepadAxisEvent{.gamepad = gamepad, .axis = axis, .value = value});
}

}  // namespace

TEST_CASE("the devices keep each axis, the gamepad pushing it furthest") {
    Devices devices;
    CHECK(devices.axis(GamepadAxis::RIGHT_X) == 0);
    push(devices, GamepadAxis::RIGHT_X, 1000, 0);
    push(devices, GamepadAxis::RIGHT_X, -20000, 1);
    CHECK(devices.axis(GamepadAxis::RIGHT_X) == -20000);
    push(devices, GamepadAxis::RIGHT_X, 20000, 0);
    // A tie keeps the first gamepad's.
    CHECK(devices.axis(GamepadAxis::RIGHT_X) == 20000);
    push(devices, GamepadAxis::RIGHT_X, -32768, 2);
    CHECK(devices.axis(GamepadAxis::RIGHT_X) == -32768);
    // A gamepad gone lets go of its axes.
    devices.apply(GamepadEvent{.gamepad = 2, .connected = false});
    CHECK(devices.axis(GamepadAxis::RIGHT_X) == 20000);
    // A gamepad past the eight, and the window without the input, move nothing.
    push(devices, GamepadAxis::LEFT_Y, 30000, Devices::MAX_GAMEPADS);
    CHECK(devices.axis(GamepadAxis::LEFT_Y) == 0);
    devices.set_window({.captured = false});
    push(devices, GamepadAxis::LEFT_Y, 30000);
    CHECK(devices.axis(GamepadAxis::LEFT_Y) == 0);
}

TEST_CASE("a stick in its dead zone moves nothing") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 6000);
    push(devices, GamepadAxis::RIGHT_Y, -6000);
    CHECK(stick.advance(devices, SECOND_US) == PointerMotion{});
    CHECK(devices.motion() == PointerMotion{});
    CHECK_FALSE(devices.steered());
}

TEST_CASE("a stick at its edge moves the pointer the fastest") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 32767);
    PointerMotion total;

    for (int frame = 0; frame < 10; ++frame) {
        const PointerMotion moved = stick.advance(devices, TENTH_US);
        total.dx += moved.dx;
        total.dy += moved.dy;
    }

    CHECK(total == PointerMotion{.dx = 960, .dy = 0});
    CHECK(devices.motion() == total);
    CHECK(devices.steered());
    // Left and up go the other way.
    static_cast<void>(devices.take_motion());
    push(devices, GamepadAxis::RIGHT_X, -32768);
    CHECK(stick.advance(devices, TENTH_US).dx == -96);
    push(devices, GamepadAxis::RIGHT_X, 0);
    push(devices, GamepadAxis::RIGHT_Y, -32768);
    CHECK(stick.advance(devices, TENTH_US) == PointerMotion{.dx = 0, .dy = -96});
}

TEST_CASE("the speed grows with the square of the push past the dead zone") {
    Devices devices;
    StickPointer stick({.dead_zone = 0, .fastest = 1000});
    push(devices, GamepadAxis::RIGHT_Y, 16384);
    // Half way: a quarter of the fastest, 250 a second.
    CHECK(stick.advance(devices, TENTH_US).dy == 25);
    CHECK(stick.options().fastest == 1000);
}

TEST_CASE("a slow stick keeps the part of a pixel for the next frame") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 10000);
    std::int32_t moved = 0;
    std::int32_t frames_still = 0;

    for (int frame = 0; frame < 60; ++frame) {
        const std::int32_t dx = stick.advance(devices, SECOND_US / 60).dx;
        moved += dx;
        frames_still += dx == 0 ? 1 : 0;
    }

    CHECK(frames_still > 0);
    CHECK(moved > 0);
    // Back in the dead zone the rest is dropped.
    push(devices, GamepadAxis::RIGHT_X, 0);
    CHECK(stick.advance(devices, TENTH_US) == PointerMotion{});
    push(devices, GamepadAxis::RIGHT_X, 10000);
    CHECK(stick.advance(devices, 1) == PointerMotion{});
}

TEST_CASE("a stalled frame moves the pointer no further than the longest frame") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 32767);
    CHECK(stick.advance(devices, 10 * SECOND_US).dx == 96);
    CHECK(stick.advance(devices, -SECOND_US) == PointerMotion{});
}

TEST_CASE("a diagonal stick moves the pointer along it, no faster than at an edge") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 32767);
    push(devices, GamepadAxis::RIGHT_Y, 32767);
    const PointerMotion moved = stick.advance(devices, TENTH_US);
    CHECK(moved.dx == moved.dy);
    CHECK(moved.dx == 67);
}

TEST_CASE("the options outside their ranges are held to them") {
    Devices devices;
    push(devices, GamepadAxis::LEFT_X, 32767);
    StickPointer quick(
        {.x_axis = GamepadAxis::LEFT_X, .y_axis = GamepadAxis::LEFT_Y, .dead_zone = -5, .fastest = 1'000'000});
    CHECK(quick.advance(devices, TENTH_US).dx == 10'000);
    StickPointer stuck({.x_axis = GamepadAxis::LEFT_X, .dead_zone = 40'000, .fastest = -3});
    CHECK(stuck.advance(devices, TENTH_US) == PointerMotion{});
}

TEST_CASE("a stick's motion asked for alone is the pointer's, and moves no device") {
    Devices devices;
    StickPointer stick;
    StickPointer pointer;
    push(devices, GamepadAxis::RIGHT_X, 20000);
    push(devices, GamepadAxis::RIGHT_Y, -32767);
    for (int frame = 0; frame < 5; ++frame) {
        const PointerMotion moved = stick.motion(devices, TENTH_US / 7);
        CHECK(devices.motion() == PointerMotion{});
        Devices others = devices;
        CHECK(pointer.advance(others, TENTH_US / 7) == moved);
    }

    // The part of a pixel kept goes as the stick lets go, here too.
    push(devices, GamepadAxis::RIGHT_X, 0);
    push(devices, GamepadAxis::RIGHT_Y, 0);
    CHECK(stick.motion(devices, SECOND_US) == PointerMotion{});
}

TEST_CASE("without the input the stick's motion goes nowhere") {
    Devices devices;
    StickPointer stick;
    push(devices, GamepadAxis::RIGHT_X, 32767);
    devices.set_window({.captured = false});
    CHECK(stick.advance(devices, TENTH_US).dx == 96);
    CHECK(devices.motion() == PointerMotion{});
}

TEST_CASE("each of a stick's four directions names that stick, and a key, a button or a trigger none") {
    const StickPointerOptions right{};
    const StickPointerOptions left{.x_axis = GamepadAxis::LEFT_X, .y_axis = GamepadAxis::LEFT_Y};
    for (const bool positive : {false, true}) {
        CHECK(stick_of(Control::axis(GamepadAxis::LEFT_X, positive)) == left);
        CHECK(stick_of(Control::axis(GamepadAxis::LEFT_Y, positive)) == left);
        CHECK(stick_of(Control::axis(GamepadAxis::RIGHT_X, positive)) == right);
        CHECK(stick_of(Control::axis(GamepadAxis::RIGHT_Y, positive)) == right);
        CHECK_FALSE(stick_of(Control::axis(GamepadAxis::LEFT_TRIGGER, positive)).has_value());
        CHECK_FALSE(stick_of(Control::axis(GamepadAxis::RIGHT_TRIGGER, positive)).has_value());
    }

    CHECK_FALSE(stick_of(Key::LEFT).has_value());
    CHECK_FALSE(stick_of(GamepadButton::DPAD_LEFT).has_value());
    CHECK_FALSE(stick_of(MouseButton::LEFT).has_value());
}
