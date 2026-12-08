// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace wh::sdl {

struct Quit {};

struct WindowCloseRequested {};

// In window coordinates, as create_window takes them; a high-density display
// has more pixels.
struct WindowResized {
    int width = 0;
    int height = 0;
};

struct WindowMaximized {};

// Back from maximized or minimized.
struct WindowRestored {};

struct WindowEnteredFullscreen {};

struct WindowLeftFullscreen {};

// The window has the keyboard, or lost it to another window.
struct WindowFocusGained {};

struct WindowFocusLost {};

// A screen was connected or taken away, or the window went onto another
// screen.
struct ScreensChanged {};

// The modifier keys held and the lock lights on when the event happened.
struct Modifiers {
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool gui = false;
    bool caps_lock = false;
    bool num_lock = false;
    bool scroll_lock = false;

    friend bool operator==(const Modifiers&, const Modifiers&) = default;
};

// A key went down (again while held, as a repeat) or up. `key` is where it is
// on the keyboard; `layout_key` is the key the layout names, which shortcuts
// go by: Ctrl+Z on a QWERTZ keyboard is the key where QWERTY has Y. Both as
// SDL numbers them; the game and the interface each name the keys they use.
struct KeyChanged {
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    SDL_Keycode layout_key = SDLK_UNKNOWN;
    bool down = false;
    bool repeat = false;
    Modifiers modifiers{};

    friend bool operator==(const KeyChanged&, const KeyChanged&) = default;
};

// UTF-8, as the platform's text input gives it.
struct TextTyped {
    std::string text;
};

// The mouse events' positions are in pixels, as the window draws, and their
// modifiers are the ones held when the event was polled. `button` is SDL's
// number for it, SDL_BUTTON_LEFT to SDL_BUTTON_X2 and past them a mouse's
// extra ones.
struct MouseButtonChanged {
    std::uint8_t button = SDL_BUTTON_LEFT;
    bool down = false;
    float x = 0.0F;
    float y = 0.0F;
    Modifiers modifiers{};
};

// `dx` and `dy` are the move as the platform measures it.
struct MouseMoved {
    float x = 0.0F;
    float y = 0.0F;
    float dx = 0.0F;
    float dy = 0.0F;
    Modifiers modifiers{};
};

// Positive away from the user and to the right: `x` and `y` as far as the
// wheel turned, the notches whole ones, SDL keeping the fractions for later.
struct MouseWheel {
    float x = 0.0F;
    float y = 0.0F;
    int notches_x = 0;
    int notches_y = 0;
    Modifiers modifiers{};
};

// The pointer left the window.
struct MouseLeft {};

// A gamepad was connected or removed. `gamepad` is its slot (Gamepads), in this and the
// other gamepad events.
struct GamepadConnected {
    std::uint8_t gamepad = 0;
    bool connected = false;

    friend bool operator==(const GamepadConnected&, const GamepadConnected&) = default;
};

struct GamepadButtonChanged {
    std::uint8_t gamepad = 0;
    SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_SOUTH;
    bool down = false;

    friend bool operator==(const GamepadButtonChanged&, const GamepadButtonChanged&) = default;
};

// In SDL's range: a stick from -32768 to 32767, negative left and up, and a
// trigger from 0, at rest, to 32767.
struct GamepadAxisMoved {
    std::uint8_t gamepad = 0;
    SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_LEFTX;
    std::int16_t value = 0;

    friend bool operator==(const GamepadAxisMoved&, const GamepadAxisMoved&) = default;
};

// A folder dialog answered: FolderDialog::take_answer has its answer. It
// wakes a wait_event, so the answer is taken while the window is minimized.
struct FolderDialogAnswered {};

using Event = std::variant<Quit, WindowCloseRequested, WindowResized, WindowMaximized, WindowRestored,
                           WindowEnteredFullscreen, WindowLeftFullscreen, WindowFocusGained, WindowFocusLost,
                           ScreensChanged, KeyChanged, TextTyped, MouseButtonChanged, MouseMoved, MouseWheel, MouseLeft,
                           GamepadConnected, GamepadButtonChanged, GamepadAxisMoved, FolderDialogAnswered>;

class Gamepads;

// The queue's next event, skipping the ones Event doesn't hold; none once it
// is empty. The gamepads' events come only through the gamepads that open them.
[[nodiscard]] std::optional<Event> poll_event();
[[nodiscard]] std::optional<Event> poll_event(Gamepads& gamepads);
// The same once the queue has one: it sleeps until then, so a loop with
// nothing to draw doesn't spin. The gamepads go unread while it waits, so a
// gamepad doesn't end the wait; the next poll reads them again. None only when
// SDL can't wait, or once the time is `until_ms`, in milliseconds as ticks
// counts them, with still no event: for a loop with work due by then.
[[nodiscard]] std::optional<Event> wait_event(Gamepads& gamepads, std::optional<std::uint64_t> until_ms = std::nullopt);

}  // namespace wh::sdl
