// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/pointer.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::controls;

namespace {

void button(Devices& devices, MouseButton which, bool down) {
    devices.apply(PointerButtonEvent{.button = which, .down = down});
}

constexpr PointerButtons PRIMARY = PointerButtons::from_bits(1);
constexpr PointerButtons SECONDARY = PointerButtons::from_bits(2);

}  // namespace

TEST_CASE("a set of pointer buttons holds WA.exe's three bits") {
    CHECK(PointerButtons{}.bits() == 0);
    CHECK(PointerButtons::all().bits() == 7);
    CHECK(PointerButtons::from_bits(0xFFFFFFFF) == PointerButtons::all());
    const PointerButtons both = PointerButtons::from_bits(5);
    CHECK(both.has(PointerButton::PRIMARY));
    CHECK_FALSE(both.has(PointerButton::SECONDARY));
    CHECK(both.has(PointerButton::TERTIARY));
}

TEST_CASE("a read gives the motion since the last commit and the buttons down") {
    Devices devices;
    Pointer pointer;
    devices.apply(PointerMotion{.dx = 4, .dy = -1});
    button(devices, MouseButton::LEFT, true);
    button(devices, MouseButton::MIDDLE, true);
    CHECK(pointer.read(devices) ==
          PointerReading{.motion = {.dx = 4, .dy = -1}, .buttons = PointerButtons::from_bits(5)});
    // A read changes nothing it reports.
    CHECK(pointer.read(devices).motion == PointerMotion{.dx = 4, .dy = -1});
    Pointer::commit(devices);
    CHECK(pointer.read(devices).motion == PointerMotion{});
}

TEST_CASE("a consumed button is not reported again until a read sees it up") {
    Devices devices;
    Pointer pointer;
    button(devices, MouseButton::LEFT, true);
    button(devices, MouseButton::RIGHT, true);
    pointer.consume(devices, PRIMARY);
    CHECK(pointer.read(devices).buttons == SECONDARY);
    CHECK_FALSE(pointer.armed().has(PointerButton::PRIMARY));
    // Released and pressed again between two reads: the reads never saw it up.
    button(devices, MouseButton::LEFT, false);
    button(devices, MouseButton::LEFT, true);
    CHECK(pointer.read(devices).buttons == SECONDARY);
    button(devices, MouseButton::LEFT, false);
    CHECK(pointer.read(devices).buttons == SECONDARY);
    button(devices, MouseButton::LEFT, true);
    CHECK(pointer.read(devices).buttons == PointerButtons::from_bits(3));
}

TEST_CASE("consuming a button that is up changes nothing") {
    Devices devices;
    Pointer pointer;
    pointer.consume(devices, PointerButtons::all());
    CHECK(pointer.armed() == PointerButtons::all());
    button(devices, MouseButton::RIGHT, true);
    CHECK(pointer.read(devices).buttons == SECONDARY);
}

TEST_CASE("other controls can be the pointer's buttons") {
    Devices devices;
    Pointer pointer;
    pointer.set_controls(PointerButton::PRIMARY, {Control(GamepadButton::SOUTH)});
    pointer.set_controls(PointerButton::SECONDARY, {Control(MouseButton::RIGHT), Control(GamepadButton::EAST)});
    pointer.set_controls(PointerButton::TERTIARY, {});
    CHECK(pointer.controls(PointerButton::SECONDARY).size() == 2);
    CHECK(pointer.controls(PointerButton::SECONDARY)[1] == Control(GamepadButton::EAST));
    CHECK(pointer.controls(PointerButton::TERTIARY).empty());
    button(devices, MouseButton::LEFT, true);
    devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = true});
    CHECK(pointer.held(devices, PointerButton::SECONDARY));
    CHECK_FALSE(pointer.held(devices, PointerButton::PRIMARY));
    CHECK(pointer.read(devices).buttons == SECONDARY);
    // Either of a button's controls holds it.
    devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = false});
    button(devices, MouseButton::RIGHT, true);
    CHECK(pointer.held(devices, PointerButton::SECONDARY));
}

TEST_CASE("the pointer's buttons are the mouse's own unless set") {
    const Pointer pointer;
    CHECK(pointer.controls(PointerButton::PRIMARY).front() == Control(MouseButton::LEFT));
    CHECK(pointer.controls(PointerButton::SECONDARY).front() == Control(MouseButton::RIGHT));
    CHECK(pointer.controls(PointerButton::TERTIARY).front() == Control(MouseButton::MIDDLE));
}
