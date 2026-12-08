// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/events.hh>

#include <input/registered_events.hh>

#include <wh/sdl/input/gamepads.hh>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace wh::sdl {

namespace {

constexpr float UNSCALED = 1.0F;

Modifiers modifiers(std::uint32_t held) {
    return {.shift = (held & SDL_KMOD_SHIFT) != 0,
            .ctrl = (held & SDL_KMOD_CTRL) != 0,
            .alt = (held & SDL_KMOD_ALT) != 0,
            .gui = (held & SDL_KMOD_GUI) != 0,
            .caps_lock = (held & SDL_KMOD_CAPS) != 0,
            .num_lock = (held & SDL_KMOD_NUM) != 0,
            .scroll_lock = (held & SDL_KMOD_SCROLL) != 0};
}

KeyChanged key_changed(const SDL_KeyboardEvent& changed) {
    return {.key = changed.scancode,
            .layout_key = changed.key,
            .down = changed.down,
            .repeat = changed.repeat,
            .modifiers = modifiers(changed.mod)};
}

// Pixels per window coordinate; a window SDL doesn't know, as a pushed
// event's may be, is taken as unscaled.
float pixel_density(SDL_WindowID id) {
    SDL_Window* window = SDL_GetWindowFromID(id);
    if (window == nullptr) {
        return UNSCALED;
    }

    const float density = SDL_GetWindowPixelDensity(window);
    return density > 0.0F ? density : UNSCALED;
}

MouseButtonChanged mouse_button_changed(const SDL_MouseButtonEvent& changed) {
    const float density = pixel_density(changed.windowID);
    return MouseButtonChanged{.button = changed.button,
                              .down = changed.down,
                              .x = changed.x * density,
                              .y = changed.y * density,
                              .modifiers = modifiers(SDL_GetModState())};
}

MouseMoved mouse_moved(const SDL_MouseMotionEvent& moved) {
    const float density = pixel_density(moved.windowID);
    return {.x = moved.x * density,
            .y = moved.y * density,
            .dx = moved.xrel,
            .dy = moved.yrel,
            .modifiers = modifiers(SDL_GetModState())};
}

MouseWheel mouse_wheel(const SDL_MouseWheelEvent& turned) {
    return {.x = turned.x,
            .y = turned.y,
            .notches_x = turned.integer_x,
            .notches_y = turned.integer_y,
            .modifiers = modifiers(SDL_GetModState())};
}

// The event SDL's event is, for the events every poll knows.
std::optional<Event> event_of(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
        return Quit{};
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        return WindowCloseRequested{};
    case SDL_EVENT_WINDOW_RESIZED:
        return WindowResized{.width = event.window.data1, .height = event.window.data2};
    case SDL_EVENT_WINDOW_MAXIMIZED:
        return WindowMaximized{};
    case SDL_EVENT_WINDOW_RESTORED:
        return WindowRestored{};
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        return WindowEnteredFullscreen{};
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        return WindowLeftFullscreen{};
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        return WindowFocusGained{};
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        return WindowFocusLost{};
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        return ScreensChanged{};
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        return key_changed(event.key);
    case SDL_EVENT_TEXT_INPUT:
        // Copied now: SDL frees the text at the next poll.
        return TextTyped{.text = event.text.text != nullptr ? event.text.text : ""};
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return mouse_button_changed(event.button);
    case SDL_EVENT_MOUSE_MOTION:
        return mouse_moved(event.motion);
    case SDL_EVENT_MOUSE_WHEEL:
        return mouse_wheel(event.wheel);
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        return MouseLeft{};
    default:
        break;
    }

    // Registered, so no case of its own.
    const std::uint32_t answered = folder_dialog_answered_type();
    if (answered != 0 && event.type == answered) {
        return FolderDialogAnswered{};
    }

    return std::nullopt;
}

bool from_a_gamepad(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return true;
    default:
        return false;
    }
}

}  // namespace

std::uint32_t folder_dialog_answered_type() {
    static const std::uint32_t REGISTERED_TYPE = SDL_RegisterEvents(1);
    return REGISTERED_TYPE;
}

std::optional<Event> poll_event() {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (auto happened = event_of(event)) {
            return happened;
        }
    }

    return std::nullopt;
}

std::optional<Event> poll_event(Gamepads& gamepads) {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (auto happened = from_a_gamepad(event) ? gamepads.gamepad_event(event) : event_of(event)) {
            return happened;
        }
    }

    return std::nullopt;
}

// While a gamepad is open, SDL wakes every millisecond of a wait to read it.
std::optional<Event> wait_event(Gamepads& gamepads, std::optional<std::uint64_t> until_ms) {
    // One wait: without a time, until an event; with one, for what's left
    // until it, and past it only what the queue holds. False for no event.
    const auto waited = [until_ms](SDL_Event& event) {
        if (!until_ms) {
            return SDL_WaitEvent(&event);
        }

        const std::uint64_t now = SDL_GetTicks();
        if (now >= *until_ms) {
            return SDL_PollEvent(&event);
        }

        return SDL_WaitEventTimeout(&event,
                                    static_cast<Sint32>(std::min<std::uint64_t>(*until_ms - now, SDL_MAX_SINT32)));
    };

    SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");
    std::optional<Event> happened;
    SDL_Event event{};
    while (!happened && waited(event)) {
        happened = from_a_gamepad(event) ? gamepads.gamepad_event(event) : event_of(event);
    }

    SDL_ResetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS);
    return happened;
}

}  // namespace wh::sdl
