// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/input_event.hh>
#include <wh/controls/events/key.hh>
#include <wh/sdl/input/events.hh>

#include <cstdint>
#include <optional>

namespace wh::game {

// The keyboard, typed text, the mouse and the gamepads, from SDL's numbers to
// wh-controls' names, which the match reads; what wh-controls has no name for
// reaches nothing. Keys go by where they are on the keyboard, as WA's do.
class GameInput {
public:
    // How far a stick is pushed before the game takes it as a direction:
    // half way.
    static constexpr std::int16_t STICK_THRESHOLD = 16384;

    // The control a press is, for a binding to name: none for a release, a
    // key's repeat, a stick or a trigger short of STICK_THRESHOLD, and what
    // wh-controls has no name for.
    [[nodiscard]] static std::optional<controls::Control> pressed(const sdl::KeyChanged& changed);
    [[nodiscard]] static std::optional<controls::Control> pressed(const sdl::MouseButtonChanged& changed);
    [[nodiscard]] static std::optional<controls::Control> pressed(const sdl::GamepadButtonChanged& changed);
    [[nodiscard]] static std::optional<controls::Control> pressed(const sdl::GamepadAxisMoved& moved);
    // The key let go: none for a press and what wh-controls has no name for.
    [[nodiscard]] static std::optional<controls::Control> released(const sdl::KeyChanged& changed);
    // The stick's or the trigger's axis moved; none for one wh-controls has
    // no name for.
    [[nodiscard]] static std::optional<controls::GamepadAxis> axis_of(const sdl::GamepadAxisMoved& moved);

    void apply(const sdl::KeyChanged& changed);
    void apply(const sdl::TextTyped& typed);
    void apply(const sdl::MouseButtonChanged& changed);
    void apply(const sdl::MouseMoved& moved);
    void apply(const sdl::MouseWheel& turned);
    void apply(const sdl::MouseLeft& left);
    void apply(const sdl::GamepadConnected& connected);
    void apply(const sdl::GamepadButtonChanged& changed);
    void apply(const sdl::GamepadAxisMoved& moved);

    [[nodiscard]] const controls::Devices& devices() const { return devices_; }

    // A match this machine plays reads the devices, and takes the presses
    // it read.
    [[nodiscard]] controls::Devices& devices() { return devices_; }

    // What the devices keep until a match reads it, and none read: the
    // pointer's moves, the wheel's turns and typed text, as a recording
    // played leaves them. A match about to read them starts from none.
    void drop_unread();

private:
    void send_to_devices(const controls::InputEvent& event);
    void send_lock_change(controls::Key key, bool on, bool was_on);

    controls::Devices devices_;
    // SDL reports the locks only with key events, so a lock's change shows
    // against the last one.
    sdl::Modifiers last_modifiers_;
    // wh-controls moves by whole pixels; the rest of a move waits here, so
    // slow moves add up.
    float carried_dx_ = 0.0F;
    float carried_dy_ = 0.0F;
};

}  // namespace wh::game
