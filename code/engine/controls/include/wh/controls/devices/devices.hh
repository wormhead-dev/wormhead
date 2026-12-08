// SPDX-License-Identifier: GPL-3.0-or-later
// What every control is doing, kept from the app's events: down or up, how
// many presses and strokes it has had, the lock keys' lights, typed text, the
// pointer's motion and the wheel. The edge models (actions/edge_model.hh) read
// it.
//
// It also keeps the press latches of WA.exe's edge model, the way its window
// procedure keeps them: one per control, with the two Shift, Ctrl and Alt keys
// sharing one as Windows' unsided keys do and the keypad's Enter sharing
// Return's, a stroke freeing a repeating latch and a release freeing any.
#pragma once

#include <wh/controls/devices/event_outcome.hh>
#include <wh/controls/devices/latch.hh>
#include <wh/controls/devices/window_state.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/input_event.hh>

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::controls {

class Devices {
public:
    // The typed characters kept until read: WA.exe's ring of 256 with one
    // always free.
    static constexpr std::size_t TEXT_CAPACITY = 255;
    static constexpr std::size_t MAX_GAMEPADS = 8;
    // How far a stick or trigger must go to count as pressed.
    static constexpr std::int16_t AXIS_THRESHOLD = 16384;

    void set_window(const WindowState& window) { window_ = window; }

    [[nodiscard]] const WindowState& window() const { return window_; }

    // One event, in the order they happened (keys, characters, motion and
    // buttons, as the game's window takes them).
    EventOutcome apply(const InputEvent& event);

    // The control is down.
    [[nodiscard]] bool down(Control control) const { return controls_[control.index()].down; }

    // How far the axis is pushed (gamepad_axis.hh's range): the furthest of the
    // gamepads that push it, the first of them on a tie; 0 when none does.
    [[nodiscard]] std::int16_t axis(GamepadAxis axis) const;

    // Up-to-down changes so far.
    [[nodiscard]] std::uint32_t presses(Control control) const { return controls_[control.index()].presses; }

    // Down events so far, auto-repeats included.
    [[nodiscard]] std::uint32_t strokes(Control control) const { return controls_[control.index()].strokes; }

    // Caps, Num or Scroll Lock is on, as the platform reported it.
    [[nodiscard]] bool lock_on(Key key) const;

    // Shift (either), Ctrl or Alt, from the control state.
    [[nodiscard]] bool shift() const { return down(Key::LEFT_SHIFT) || down(Key::RIGHT_SHIFT); }

    [[nodiscard]] bool ctrl() const { return down(Key::LEFT_CTRL) || down(Key::RIGHT_CTRL); }

    [[nodiscard]] bool alt() const { return down(Key::LEFT_ALT) || down(Key::RIGHT_ALT); }

    // WA.exe's tables: the shared slot's down byte and latch.
    [[nodiscard]] bool slot_down(Control control) const { return slots_[slot(control)].down; }

    [[nodiscard]] Latch latch(Control control) const { return slots_[slot(control)].latch; }

    void set_latch(Control control, Latch latch) { slots_[slot(control)].latch = latch; }

    // The slot let go of in WA.exe's tables and in the system's own key state
    // (WA's Shift+Esc); the control state is left alone.
    void release_slot(Control control);
    // The keyboard's slots from the system's own key state, every key held down
    // and latched REPEATING.
    void resync_keyboard();
    // The window minimised: the match lets go of the cursor and WA.exe's tables
    // are cleared.
    void suspend_display();
    // Shown again: the match takes the cursor unless Ctrl+G grabs it, and the
    // keyboard is read back from the system.
    void resume_display();

    // The oldest typed character not read yet.
    [[nodiscard]] std::optional<char32_t> next_character();

    // The motion since it was last taken.
    [[nodiscard]] PointerMotion motion() const { return motion_; }

    // The motion and the wheel since the last call, then zero, as WA.exe's
    // pointer zeroes its own once the motion is used.
    [[nodiscard]] PointerMotion take_motion();

    // Motion a gamepad's stick made as the pointer's (StickPointer), added to
    // the mouse's as theirs is. WA.exe has no such thing.
    void steer(const PointerMotion& moved);

    // Whether a stick made some of the motion not taken yet (steer).
    [[nodiscard]] bool steered() const { return steered_; }

    [[nodiscard]] WheelEvent take_wheel();

    // The system's own key state (GetKeyState, which the window procedure's
    // checks ask): every key event moves it, also those the match does not
    // take.
    [[nodiscard]] bool system_down(Key key) const { return system_down_[static_cast<std::size_t>(key)]; }

    // Ctrl was down at the last Scroll Lock press.
    [[nodiscard]] bool scroll_lock_with_ctrl() const { return scroll_lock_with_ctrl_; }

    // The shared slot of a control in WA.exe's tables.
    [[nodiscard]] static std::size_t slot(Control control);

private:
    struct ControlState {
        bool down = false;
        std::uint32_t presses = 0;
        std::uint32_t strokes = 0;
    };

    struct Slot {
        bool down = false;
        Latch latch = Latch::NONE;
    };

    EventOutcome apply_key(const KeyEvent& event);
    EventOutcome take_key(Key key, bool down, WindowRequest request);
    EventOutcome apply_button(const PointerButtonEvent& event);
    EventOutcome apply_text(const TextEvent& event);
    EventOutcome apply_gamepad_button(const GamepadButtonEvent& event);
    EventOutcome apply_gamepad_axis(const GamepadAxisEvent& event);
    void release_gamepad(std::uint8_t gamepad);
    void set_gamepad_control(std::uint8_t gamepad, Control control, bool down);
    // A control goes down (again) or up, in the control state and its slot.
    void stroke(Control control);
    void release(Control control);
    [[nodiscard]] bool system_shift() const;
    [[nodiscard]] bool system_ctrl() const;
    [[nodiscard]] bool system_alt() const;

    WindowState window_;
    std::array<ControlState, CONTROL_COUNT> controls_{};
    std::array<Slot, CONTROL_COUNT> slots_{};
    std::array<bool, KEY_COUNT> system_down_{};
    // Which gamepads hold each gamepad control, so a control is down while any does.
    std::array<std::bitset<MAX_GAMEPADS>, CONTROL_COUNT> gamepad_holders_{};
    // Each gamepad's axes as it last moved them.
    std::array<std::array<std::int16_t, GAMEPAD_AXIS_COUNT>, MAX_GAMEPADS> axes_{};
    std::array<char32_t, TEXT_CAPACITY + 1> text_{};
    std::size_t text_write_ = 0;
    std::size_t text_read_ = 0;
    PointerMotion motion_{};
    bool steered_ = false;
    WheelEvent wheel_{};
    bool caps_lock_ = false;
    bool num_lock_ = false;
    bool scroll_lock_ = false;
    bool scroll_lock_with_ctrl_ = false;
};

}  // namespace wh::controls
