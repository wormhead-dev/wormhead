// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/game_input.hh>

#include <wh/controls/devices/event_outcome.hh>
#include <wh/controls/devices/window_request.hh>
#include <wh/controls/events/control_name.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_axis_event.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/gamepad_button_event.hh>
#include <wh/controls/events/gamepad_event.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/lock_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/events/text_event.hh>
#include <wh/controls/events/wheel_event.hh>
#include <wh/sdl/input/gamepads.hh>
#include <wh/sdl/input/text.hh>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace wh::game {

static_assert(sdl::Gamepads::SLOTS == controls::Devices::MAX_GAMEPADS);
static_assert(GameInput::STICK_THRESHOLD == controls::Devices::AXIS_THRESHOLD);

namespace {

constexpr char32_t RETURN_CHARACTER = U'\r';

// SDL numbers scancodes as USB HID does, as controls::Key does; the ones past
// a byte are keys the game has no place for.
std::optional<controls::Key> key_of(SDL_Scancode scancode) {
    const auto number = static_cast<std::uint32_t>(scancode);
    if (number >= controls::KEY_COUNT) {
        return std::nullopt;
    }

    return static_cast<controls::Key>(number);
}

std::optional<controls::MouseButton> mouse_button_of(std::uint8_t button) {
    switch (button) {
    case SDL_BUTTON_LEFT:
        return controls::MouseButton::LEFT;
    case SDL_BUTTON_MIDDLE:
        return controls::MouseButton::MIDDLE;
    case SDL_BUTTON_RIGHT:
        return controls::MouseButton::RIGHT;
    case SDL_BUTTON_X1:
        return controls::MouseButton::BACK;
    case SDL_BUTTON_X2:
        return controls::MouseButton::FORWARD;
    default:
        return std::nullopt;
    }
}

std::optional<controls::GamepadButton> gamepad_button_of(SDL_GamepadButton button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return controls::GamepadButton::SOUTH;
    case SDL_GAMEPAD_BUTTON_EAST:
        return controls::GamepadButton::EAST;
    case SDL_GAMEPAD_BUTTON_WEST:
        return controls::GamepadButton::WEST;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return controls::GamepadButton::NORTH;
    case SDL_GAMEPAD_BUTTON_BACK:
        return controls::GamepadButton::BACK;
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return controls::GamepadButton::GUIDE;
    case SDL_GAMEPAD_BUTTON_START:
        return controls::GamepadButton::START;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return controls::GamepadButton::LEFT_STICK;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return controls::GamepadButton::RIGHT_STICK;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return controls::GamepadButton::LEFT_SHOULDER;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return controls::GamepadButton::RIGHT_SHOULDER;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return controls::GamepadButton::DPAD_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return controls::GamepadButton::DPAD_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return controls::GamepadButton::DPAD_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return controls::GamepadButton::DPAD_RIGHT;
    default:
        // The paddles, the touchpad and the extra buttons some gamepads have.
        return std::nullopt;
    }
}

std::optional<controls::GamepadAxis> gamepad_axis_of(SDL_GamepadAxis axis) {
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
        return controls::GamepadAxis::LEFT_X;
    case SDL_GAMEPAD_AXIS_LEFTY:
        return controls::GamepadAxis::LEFT_Y;
    case SDL_GAMEPAD_AXIS_RIGHTX:
        return controls::GamepadAxis::RIGHT_X;
    case SDL_GAMEPAD_AXIS_RIGHTY:
        return controls::GamepadAxis::RIGHT_Y;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        return controls::GamepadAxis::LEFT_TRIGGER;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
        return controls::GamepadAxis::RIGHT_TRIGGER;
    default:
        return std::nullopt;
    }
}

std::string_view request_name(controls::WindowRequest request) {
    switch (request) {
    case controls::WindowRequest::SCREENSHOT:
        return "screenshot";
    case controls::WindowRequest::MAP_CAPTURE:
        return "map capture";
    case controls::WindowRequest::PALETTE_RESET:
        return "palette reset";
    case controls::WindowRequest::CURSOR_GRAB:
        return "cursor grab";
    case controls::WindowRequest::CAPTURE_CURSOR:
        return "capture cursor";
    default:
        return "none";
    }
}

std::string_view change_name(const sdl::KeyChanged& changed) {
    if (!changed.down) {
        return "up";
    }

    return changed.repeat ? "down (repeat)" : "down";
}

}  // namespace

std::optional<controls::Control> GameInput::pressed(const sdl::KeyChanged& changed) {
    if (!changed.down || changed.repeat) {
        return std::nullopt;
    }

    return key_of(changed.key);
}

std::optional<controls::Control> GameInput::released(const sdl::KeyChanged& changed) {
    if (changed.down) {
        return std::nullopt;
    }

    return key_of(changed.key);
}

std::optional<controls::Control> GameInput::pressed(const sdl::MouseButtonChanged& changed) {
    if (!changed.down) {
        return std::nullopt;
    }

    const auto button = mouse_button_of(changed.button);
    return button ? std::optional<controls::Control>(*button) : std::nullopt;
}

std::optional<controls::Control> GameInput::pressed(const sdl::GamepadButtonChanged& changed) {
    if (!changed.down) {
        return std::nullopt;
    }

    return gamepad_button_of(changed.button);
}

std::optional<controls::GamepadAxis> GameInput::axis_of(const sdl::GamepadAxisMoved& moved) {
    return gamepad_axis_of(moved.axis);
}

std::optional<controls::Control> GameInput::pressed(const sdl::GamepadAxisMoved& moved) {
    const auto axis = gamepad_axis_of(moved.axis);
    if (!axis || (moved.value > -STICK_THRESHOLD && moved.value < STICK_THRESHOLD)) {
        return std::nullopt;
    }

    return controls::Control::axis(*axis, moved.value > 0);
}

void GameInput::apply(const sdl::KeyChanged& changed) {
    const sdl::Modifiers& now = changed.modifiers;
    send_lock_change(controls::Key::CAPS_LOCK, now.caps_lock, last_modifiers_.caps_lock);
    send_lock_change(controls::Key::NUM_LOCK, now.num_lock, last_modifiers_.num_lock);
    send_lock_change(controls::Key::SCROLL_LOCK, now.scroll_lock, last_modifiers_.scroll_lock);
    last_modifiers_ = now;

    const auto key = key_of(changed.key);
    if (!key) {
        return;
    }

    spdlog::debug("key {} {}", controls::control_name(*key), change_name(changed));
    // A repeat is a down event too: a stroke for wh-controls, not a press.
    send_to_devices(controls::KeyEvent{.key = *key, .down = changed.down});
    // Windows types a carriage return for either Return as it goes down,
    // repeats too (WM_CHAR 13), which is what sends WA's chat line.
    if (changed.down && (*key == controls::Key::RETURN || *key == controls::Key::KP_ENTER)) {
        send_to_devices(controls::TextEvent{.code_point = RETURN_CHARACTER});
    }
}

void GameInput::apply(const sdl::TextTyped& typed) {
    spdlog::debug("text \"{}\"", typed.text);
    for (const char32_t point : sdl::code_points(typed.text)) {
        send_to_devices(controls::TextEvent{.code_point = point});
    }
}

void GameInput::apply(const sdl::MouseButtonChanged& changed) {
    const auto button = mouse_button_of(changed.button);
    if (!button) {
        return;
    }

    spdlog::debug("button {} {}", controls::control_name(*button), changed.down ? "down" : "up");
    send_to_devices(controls::PointerButtonEvent{.button = *button, .down = changed.down});
}

void GameInput::apply(const sdl::MouseMoved& moved) {
    carried_dx_ += moved.dx;
    carried_dy_ += moved.dy;
    // Toward zero, so what is carried keeps the move's sign.
    const auto dx = static_cast<std::int32_t>(carried_dx_);
    const auto dy = static_cast<std::int32_t>(carried_dy_);
    carried_dx_ -= static_cast<float>(dx);
    carried_dy_ -= static_cast<float>(dy);
    if (dx == 0 && dy == 0) {
        return;
    }

    // At trace: every move at debug would bury the other lines.
    spdlog::trace("pointer moved {} {}", dx, dy);
    send_to_devices(controls::PointerMotion{.dx = dx, .dy = dy});
}

void GameInput::apply(const sdl::MouseWheel& turned) {
    if (turned.notches_x == 0 && turned.notches_y == 0) {
        return;
    }

    spdlog::debug("wheel {} {}", turned.notches_x, turned.notches_y);
    send_to_devices(controls::WheelEvent{.x = turned.notches_x, .y = turned.notches_y});
}

void GameInput::apply(const sdl::MouseLeft& /*left*/) { spdlog::debug("pointer left the window"); }

void GameInput::apply(const sdl::GamepadConnected& connected) {
    send_to_devices(controls::GamepadEvent{.gamepad = connected.gamepad, .connected = connected.connected});
}

void GameInput::apply(const sdl::GamepadButtonChanged& changed) {
    const auto button = gamepad_button_of(changed.button);
    if (!button) {
        return;
    }

    spdlog::debug("gamepad {} {} {}", changed.gamepad, controls::control_name(*button), changed.down ? "down" : "up");
    send_to_devices(controls::GamepadButtonEvent{.gamepad = changed.gamepad, .button = *button, .down = changed.down});
}

void GameInput::apply(const sdl::GamepadAxisMoved& moved) {
    const auto axis = gamepad_axis_of(moved.axis);
    if (!axis) {
        return;
    }

    // At trace, as the pointer's moves: a stick moves on every frame.
    spdlog::trace("gamepad {} axis {} {}", moved.gamepad, std::to_underlying(*axis), moved.value);
    send_to_devices(controls::GamepadAxisEvent{.gamepad = moved.gamepad, .axis = *axis, .value = moved.value});
}

void GameInput::drop_unread() {
    static_cast<void>(devices_.take_motion());
    static_cast<void>(devices_.take_wheel());
    while (devices_.next_character()) {
    }

    carried_dx_ = 0.0F;
    carried_dy_ = 0.0F;
}

void GameInput::send_to_devices(const controls::InputEvent& event) {
    const controls::EventOutcome outcome = devices_.apply(event);
    if (outcome.request != controls::WindowRequest::NONE) {
        spdlog::debug("window request {}", request_name(outcome.request));
    }
}

void GameInput::send_lock_change(controls::Key key, bool on, bool was_on) {
    if (on == was_on) {
        return;
    }

    spdlog::debug("lock {} {}", controls::control_name(key), on ? "on" : "off");
    send_to_devices(controls::LockEvent{.key = key, .on = on});
}

}  // namespace wh::game
