// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/devices.hh>

#include <bit>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <variant>

namespace wh::controls {

namespace {

constexpr std::array GAMEPAD_AXES{GamepadAxis::LEFT_X,  GamepadAxis::LEFT_Y,       GamepadAxis::RIGHT_X,
                                  GamepadAxis::RIGHT_Y, GamepadAxis::LEFT_TRIGGER, GamepadAxis::RIGHT_TRIGGER};

// WA.exe adds the motion as 32-bit integers; a sum past the range wraps.
[[nodiscard]] std::int32_t wrapping_add(std::int32_t a, std::int32_t b) {
    return std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(a) + std::bit_cast<std::uint32_t>(b));
}

}  // namespace

std::size_t Devices::slot(Control control) {
    if (!control.is_key()) {
        return control.index();
    }

    switch (control.key()) {
    case Key::RIGHT_SHIFT:
        return Control(Key::LEFT_SHIFT).index();
    case Key::RIGHT_CTRL:
        return Control(Key::LEFT_CTRL).index();
    case Key::RIGHT_ALT:
        return Control(Key::LEFT_ALT).index();
    case Key::KP_ENTER:
        return Control(Key::RETURN).index();
    default:
        return control.index();
    }
}

EventOutcome Devices::apply(const InputEvent& event) {
    return std::visit(
        [this](const auto& value) -> EventOutcome {
            using Event = std::decay_t<decltype(value)>;

            if constexpr (std::is_same_v<Event, KeyEvent>) {
                return apply_key(value);
            } else if constexpr (std::is_same_v<Event, LockEvent>) {
                if (value.key == Key::CAPS_LOCK) {
                    caps_lock_ = value.on;
                } else if (value.key == Key::NUM_LOCK) {
                    num_lock_ = value.on;
                } else if (value.key == Key::SCROLL_LOCK) {
                    scroll_lock_ = value.on;
                }

                return {};
            } else if constexpr (std::is_same_v<Event, TextEvent>) {
                return apply_text(value);
            } else if constexpr (std::is_same_v<Event, PointerMotion>) {
                // WM_MOUSEMOVE: only while the match owns the cursor, and never
                // the end of the match.
                if (window_.captured) {
                    motion_.dx = wrapping_add(motion_.dx, value.dx);
                    motion_.dy = wrapping_add(motion_.dy, value.dy);
                }

                return {};
            } else if constexpr (std::is_same_v<Event, PointerButtonEvent>) {
                return apply_button(value);
            } else if constexpr (std::is_same_v<Event, WheelEvent>) {
                if (window_.captured) {
                    wheel_.x = wrapping_add(wheel_.x, value.x);
                    wheel_.y = wrapping_add(wheel_.y, value.y);
                }

                return {};
            } else if constexpr (std::is_same_v<Event, GamepadButtonEvent>) {
                return apply_gamepad_button(value);
            } else if constexpr (std::is_same_v<Event, GamepadAxisEvent>) {
                return apply_gamepad_axis(value);
            } else {
                static_assert(std::is_same_v<Event, GamepadEvent>);

                if (!value.connected) {
                    release_gamepad(value.gamepad);
                }

                return {};
            }
        },
        event);
}

// The window's WM_KEYDOWN and WM_KEYUP.
EventOutcome Devices::apply_key(const KeyEvent& event) {
    system_down_[static_cast<std::size_t>(event.key)] = event.down;

    if (!window_.captured) {
        return {};
    }

    if (event.down && window_.shortcuts) {
        switch (event.key) {
        case Key::PAUSE:
            if (system_shift()) {
                return take_key(event.key, true, WindowRequest::PALETTE_RESET);
            }

            return take_key(event.key, true, system_alt() ? WindowRequest::MAP_CAPTURE : WindowRequest::SCREENSHOT);
        case Key::G:
            if (window_.cursor_grab_allowed && system_ctrl() && !system_alt() && !system_shift()) {
                return {.request = WindowRequest::CURSOR_GRAB};
            }

            break;
        case Key::F4:
            if (system_alt() && !system_ctrl()) {
                return {.ends_match = true};
            }

            break;
        default:
            break;
        }
    }

    if (event.down && event.key == Key::SCROLL_LOCK) {
        scroll_lock_with_ctrl_ = system_ctrl();
    }

    return take_key(event.key, event.down, WindowRequest::NONE);
}

// The tail every key the window passes on reaches.
EventOutcome Devices::take_key(Key key, bool down, WindowRequest request) {
    if (window_.ends_on_input) {
        return {.request = request, .ends_match = true};
    }

    if (down) {
        stroke(key);
    } else {
        release(key);
    }

    return {.request = request};
}

// The window's button messages. A button past the five the devices know is no
// control, and is left alone.
EventOutcome Devices::apply_button(const PointerButtonEvent& event) {
    if (std::to_underlying(event.button) >= MOUSE_BUTTON_COUNT) {
        return {};
    }

    if (event.down && !window_.captured) {
        // The click takes the cursor back and is not passed on.
        window_.captured = true;
        resync_keyboard();
        return {.request = WindowRequest::CAPTURE_CURSOR};
    }

    if (window_.ends_on_input) {
        return {.ends_match = true};
    }

    if (event.down) {
        stroke(event.button);
    } else {
        release(event.button);
    }

    return {};
}

// The window's WM_CHAR.
EventOutcome Devices::apply_text(const TextEvent& event) {
    if (!window_.captured) {
        return {};
    }

    if (window_.ends_on_input) {
        return {.ends_match = true};
    }

    const std::size_t next = (text_write_ + 1) % text_.size();
    if (next == text_read_ || event.code_point == 0) {
        return {};
    }

    text_[text_write_] = event.code_point;
    text_write_ = next;
    return {};
}

// A gamepad, button or axis past the ones the devices know is left alone.
EventOutcome Devices::apply_gamepad_button(const GamepadButtonEvent& event) {
    if (!window_.captured || event.gamepad >= MAX_GAMEPADS ||
        std::to_underlying(event.button) >= GAMEPAD_BUTTON_COUNT) {
        return {};
    }

    if (window_.ends_on_input) {
        return {.ends_match = true};
    }

    set_gamepad_control(event.gamepad, event.button, event.down);
    return {};
}

EventOutcome Devices::apply_gamepad_axis(const GamepadAxisEvent& event) {
    if (!window_.captured || event.gamepad >= MAX_GAMEPADS || std::to_underlying(event.axis) >= GAMEPAD_AXIS_COUNT) {
        return {};
    }

    const bool negative = event.value <= -AXIS_THRESHOLD;
    const bool positive = event.value >= AXIS_THRESHOLD;

    if (window_.ends_on_input) {
        return {.ends_match = negative || positive};
    }

    axes_[event.gamepad][std::to_underlying(event.axis)] = event.value;
    set_gamepad_control(event.gamepad, Control::axis(event.axis, false), negative);
    set_gamepad_control(event.gamepad, Control::axis(event.axis, true), positive);
    return {};
}

std::int16_t Devices::axis(GamepadAxis axis) const {
    std::int16_t furthest = 0;

    for (const auto& gamepad : axes_) {
        const std::int16_t value = gamepad[std::to_underlying(axis)];

        // On 32 bits: -32768 has no opposite in 16.
        if (std::abs(std::int32_t{value}) > std::abs(std::int32_t{furthest})) {
            furthest = value;
        }
    }

    return furthest;
}

void Devices::set_gamepad_control(std::uint8_t gamepad, Control control, bool down) {
    auto& holders = gamepad_holders_[control.index()];
    const bool was_down = holders.any();
    holders.set(gamepad, down);

    if (!was_down && holders.any()) {
        stroke(control);
    } else if (was_down && holders.none()) {
        release(control);
    }
}

void Devices::release_gamepad(std::uint8_t gamepad) {
    if (gamepad >= MAX_GAMEPADS) {
        return;
    }

    for (std::size_t button = 0; button < GAMEPAD_BUTTON_COUNT; ++button) {
        set_gamepad_control(gamepad, static_cast<GamepadButton>(button), false);
    }

    axes_[gamepad] = {};

    for (const GamepadAxis axis : GAMEPAD_AXES) {
        set_gamepad_control(gamepad, Control::axis(axis, false), false);
        set_gamepad_control(gamepad, Control::axis(axis, true), false);
    }
}

void Devices::stroke(Control control) {
    ControlState& state = controls_[control.index()];
    if (!state.down) {
        state.down = true;
        ++state.presses;
    }

    ++state.strokes;
    // A key-down message frees a latch only a repeating query set.
    Slot& shared = slots_[slot(control)];
    if (shared.latch == Latch::REPEATING) {
        shared.latch = Latch::NONE;
    }

    shared.down = true;
}

void Devices::release(Control control) {
    controls_[control.index()].down = false;
    Slot& shared = slots_[slot(control)];
    shared.down = false;
    shared.latch = Latch::NONE;
}

void Devices::release_slot(Control control) {
    const std::size_t shared = slot(control);
    slots_[shared] = {};

    if (!control.is_key()) {
        return;
    }

    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        if (slot(static_cast<Key>(key)) == shared) {
            system_down_[key] = false;
        }
    }
}

void Devices::resync_keyboard() {
    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        slots_[slot(static_cast<Key>(key))] = {};
    }

    for (std::size_t key = 0; key < KEY_COUNT; ++key) {
        const bool held = system_down_[key];
        controls_[key].down = held;

        if (held) {
            slots_[slot(static_cast<Key>(key))] = {.down = true, .latch = Latch::REPEATING};
        }
    }
}

void Devices::suspend_display() {
    window_.captured = false;
    slots_ = {};
}

void Devices::resume_display() {
    window_.captured = !window_.cursor_grab_allowed;
    resync_keyboard();
}

bool Devices::lock_on(Key key) const {
    switch (key) {
    case Key::CAPS_LOCK:
        return caps_lock_;
    case Key::NUM_LOCK:
        return num_lock_;
    case Key::SCROLL_LOCK:
        return scroll_lock_;
    default:
        return false;
    }
}

std::optional<char32_t> Devices::next_character() {
    if (text_write_ == text_read_) {
        return std::nullopt;
    }

    const char32_t character = text_[text_read_];
    text_read_ = (text_read_ + 1) % text_.size();
    return character;
}

PointerMotion Devices::take_motion() {
    const PointerMotion motion = motion_;
    motion_ = {};
    steered_ = false;
    return motion;
}

void Devices::steer(const PointerMotion& moved) {
    if (window_.captured && moved != PointerMotion{}) {
        static_cast<void>(apply(moved));
        steered_ = true;
    }
}

WheelEvent Devices::take_wheel() {
    const WheelEvent wheel = wheel_;
    wheel_ = {};
    return wheel;
}

bool Devices::system_shift() const { return system_down(Key::LEFT_SHIFT) || system_down(Key::RIGHT_SHIFT); }

bool Devices::system_ctrl() const { return system_down(Key::LEFT_CTRL) || system_down(Key::RIGHT_CTRL); }

bool Devices::system_alt() const { return system_down(Key::LEFT_ALT) || system_down(Key::RIGHT_ALT); }

}  // namespace wh::controls
