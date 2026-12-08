// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller's stick as the pointer: each displayed frame the stick's
// push past its dead zone moves the pointer, slowly near the middle and fast
// at the edge, so a gamepad reaches the weapon panel, a target and the camera as
// the mouse does. The motion goes to the devices as the mouse's would
// (PointerMotion), whole pixels at a time, the rest kept for the next frame.
// WA.exe has no such thing; its matches see only the motion.
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/pointer_motion.hh>

#include <cstdint>
#include <optional>

namespace wh::controls {

struct StickPointerOptions {
    GamepadAxis x_axis = GamepadAxis::RIGHT_X;
    GamepadAxis y_axis = GamepadAxis::RIGHT_Y;
    // How far from the middle the stick still rests (XInput's own for the
    // right stick, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE).
    std::int32_t dead_zone = 8689;
    // Pixels a second with the stick at its edge; the speed grows with the
    // square of the push past the dead zone.
    std::int32_t fastest = 960;

    friend bool operator==(const StickPointerOptions&, const StickPointerOptions&) = default;
};

// The stick that `control` is one of the directions of, as a pointer's
// options: none for a key, a button or a trigger.
[[nodiscard]] std::optional<StickPointerOptions> stick_of(Control control);

class StickPointer {
public:
    // A frame longer than this moves the pointer as far as this one: a stall
    // does not throw it across the screen.
    static constexpr std::int64_t LONGEST_FRAME_US = 100'000;

    StickPointer() = default;

    explicit StickPointer(const StickPointerOptions& options) : options_(options) {}

    [[nodiscard]] const StickPointerOptions& options() const { return options_; }

    // `elapsed_us` microseconds of the stick as it is now, applied to
    // `devices` as the pointer's motion, a stick's (Devices::steer); the
    // whole pixels it moved.
    PointerMotion advance(Devices& devices, std::int64_t elapsed_us);

    // The same pixels, which go to no device: a frontend moves something of
    // its own by them, as the camera of a recording, which reads no pointer.
    [[nodiscard]] PointerMotion motion(const Devices& devices, std::int64_t elapsed_us);

    // The part of a pixel not moved yet is dropped, as when the stick lets go.
    void reset() { remainder_ = {}; }

private:
    struct Remainder {
        std::int64_t x = 0;  // billionths of a pixel
        std::int64_t y = 0;
    };

    StickPointerOptions options_{};
    Remainder remainder_{};
};

}  // namespace wh::controls
