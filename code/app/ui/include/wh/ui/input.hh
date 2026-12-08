// SPDX-License-Identifier: GPL-3.0-or-later
// The interface's input, named by the interface rather than by SDL, RmlUi or
// the game: what the pages react to. ui_input.hh turns SDL's events into it.
#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace wh::ui {

// What a gamepad asks of the interface: move the focus, press what has it,
// go back, go to the tab beside the shown one, or to the section beside the
// shown one inside its page, the page's own extra actions, or the right
// stick's choice of which of a control's values the others change.
enum class UIAction : std::uint8_t {
    UP,
    DOWN,
    LEFT,
    RIGHT,
    ACCEPT,
    BACK,
    PREVIOUS_TAB,
    NEXT_TAB,
    PREVIOUS_SECTION,
    NEXT_SECTION,
    // The shown page's own extra actions, which its footer names: Y's, X's,
    // and the Menu button's.
    EXTRA,
    ALTERNATE,
    MENU,
    // The right stick's left and right: the value before or after the one
    // chosen, on a page whose controls each hold several.
    PREVIOUS_VALUE,
    NEXT_VALUE,
};

// The keys the pages react to: moving the focus and a text field's caret,
// pressing what has the focus, editing text, and going back. A, C, V and X
// are for Ctrl's shortcuts, and Q and E go through a page's sections as the
// triggers do; F5, F6 and F7 are the page's own extra actions, as a
// gamepad's Y, X and Menu; the letters typed come as text.
enum class Key : std::uint8_t {
    UP,
    DOWN,
    LEFT,
    RIGHT,
    HOME,
    END,
    PAGE_UP,
    PAGE_DOWN,
    RETURN,
    TAB,
    SPACE,
    BACKSPACE,
    DELETE,
    ESCAPE,
    A,
    C,
    V,
    X,
    Q,
    E,
    F5,
    F6,
    F7,
};

enum class PointerButton : std::uint8_t {
    LEFT,
    RIGHT,
    MIDDLE,
    BACK,
    FORWARD,
};

// The modifier keys held when the event happened.
struct Modifiers {
    bool shift = false;
    bool ctrl = false;
    bool alt = false;

    friend bool operator==(const Modifiers&, const Modifiers&) = default;
};

// A key went down, again while it's held (a repeat), or up.
struct KeyChanged {
    Key key = Key::RETURN;
    bool down = false;
    bool repeat = false;
    Modifiers modifiers{};

    friend bool operator==(const KeyChanged&, const KeyChanged&) = default;
};

// An action went down, again while it's held, or up.
struct ActionChanged {
    UIAction action = UIAction::ACCEPT;
    bool down = false;

    friend bool operator==(const ActionChanged&, const ActionChanged&) = default;
};

// UTF-8.
struct TextTyped {
    std::string text;

    friend bool operator==(const TextTyped&, const TextTyped&) = default;
};

// The pointer's positions are in pixels, as the window draws.
struct PointerMoved {
    float x = 0.0F;
    float y = 0.0F;
    Modifiers modifiers{};

    friend bool operator==(const PointerMoved&, const PointerMoved&) = default;
};

struct PointerButtonChanged {
    PointerButton button = PointerButton::LEFT;
    bool down = false;
    float x = 0.0F;
    float y = 0.0F;
    Modifiers modifiers{};

    friend bool operator==(const PointerButtonChanged&, const PointerButtonChanged&) = default;
};

// Positive away from the user and to the right.
struct PointerWheel {
    float x = 0.0F;
    float y = 0.0F;
    Modifiers modifiers{};

    friend bool operator==(const PointerWheel&, const PointerWheel&) = default;
};

// The pointer left the window.
struct PointerLeft {
    friend bool operator==(const PointerLeft&, const PointerLeft&) = default;
};

using Event =
    std::variant<KeyChanged, ActionChanged, TextTyped, PointerMoved, PointerButtonChanged, PointerWheel, PointerLeft>;

}  // namespace wh::ui
