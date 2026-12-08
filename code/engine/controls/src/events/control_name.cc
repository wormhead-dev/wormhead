// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/events/control_name.hh>

#include <wh/ids/ascii.hh>

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <utility>

namespace wh::controls {

namespace {

struct KeyName {
    Key key;
    std::string_view name;
};

// clang-format off: one key a line reads as the table it is.
constexpr std::array<KeyName, 107> KEY_NAMES{{
    {Key::NONE, "None"},
    {Key::A, "A"},
    {Key::B, "B"},
    {Key::C, "C"},
    {Key::D, "D"},
    {Key::E, "E"},
    {Key::F, "F"},
    {Key::G, "G"},
    {Key::H, "H"},
    {Key::I, "I"},
    {Key::J, "J"},
    {Key::K, "K"},
    {Key::L, "L"},
    {Key::M, "M"},
    {Key::N, "N"},
    {Key::O, "O"},
    {Key::P, "P"},
    {Key::Q, "Q"},
    {Key::R, "R"},
    {Key::S, "S"},
    {Key::T, "T"},
    {Key::U, "U"},
    {Key::V, "V"},
    {Key::W, "W"},
    {Key::X, "X"},
    {Key::Y, "Y"},
    {Key::Z, "Z"},
    {Key::DIGIT_1, "Digit1"},
    {Key::DIGIT_2, "Digit2"},
    {Key::DIGIT_3, "Digit3"},
    {Key::DIGIT_4, "Digit4"},
    {Key::DIGIT_5, "Digit5"},
    {Key::DIGIT_6, "Digit6"},
    {Key::DIGIT_7, "Digit7"},
    {Key::DIGIT_8, "Digit8"},
    {Key::DIGIT_9, "Digit9"},
    {Key::DIGIT_0, "Digit0"},
    {Key::RETURN, "Return"},
    {Key::ESCAPE, "Escape"},
    {Key::BACKSPACE, "Backspace"},
    {Key::TAB, "Tab"},
    {Key::SPACE, "Space"},
    {Key::MINUS, "Minus"},
    {Key::EQUALS, "Equals"},
    {Key::LEFT_BRACKET, "LeftBracket"},
    {Key::RIGHT_BRACKET, "RightBracket"},
    {Key::BACKSLASH, "Backslash"},
    {Key::NON_US_HASH, "NonUsHash"},
    {Key::SEMICOLON, "Semicolon"},
    {Key::APOSTROPHE, "Apostrophe"},
    {Key::GRAVE, "Grave"},
    {Key::COMMA, "Comma"},
    {Key::PERIOD, "Period"},
    {Key::SLASH, "Slash"},
    {Key::CAPS_LOCK, "CapsLock"},
    {Key::F1, "F1"},
    {Key::F2, "F2"},
    {Key::F3, "F3"},
    {Key::F4, "F4"},
    {Key::F5, "F5"},
    {Key::F6, "F6"},
    {Key::F7, "F7"},
    {Key::F8, "F8"},
    {Key::F9, "F9"},
    {Key::F10, "F10"},
    {Key::F11, "F11"},
    {Key::F12, "F12"},
    {Key::PRINT_SCREEN, "PrintScreen"},
    {Key::SCROLL_LOCK, "ScrollLock"},
    {Key::PAUSE, "Pause"},
    {Key::INSERT, "Insert"},
    {Key::HOME, "Home"},
    {Key::PAGE_UP, "PageUp"},
    {Key::DELETE_FORWARD, "Delete"},
    {Key::END, "End"},
    {Key::PAGE_DOWN, "PageDown"},
    {Key::RIGHT, "Right"},
    {Key::LEFT, "Left"},
    {Key::DOWN, "Down"},
    {Key::UP, "Up"},
    {Key::NUM_LOCK, "NumLock"},
    {Key::KP_DIVIDE, "KpDivide"},
    {Key::KP_MULTIPLY, "KpMultiply"},
    {Key::KP_MINUS, "KpMinus"},
    {Key::KP_PLUS, "KpPlus"},
    {Key::KP_ENTER, "KpEnter"},
    {Key::KP_1, "Kp1"},
    {Key::KP_2, "Kp2"},
    {Key::KP_3, "Kp3"},
    {Key::KP_4, "Kp4"},
    {Key::KP_5, "Kp5"},
    {Key::KP_6, "Kp6"},
    {Key::KP_7, "Kp7"},
    {Key::KP_8, "Kp8"},
    {Key::KP_9, "Kp9"},
    {Key::KP_0, "Kp0"},
    {Key::KP_PERIOD, "KpPeriod"},
    {Key::NON_US_BACKSLASH, "NonUsBackslash"},
    {Key::APPLICATION, "Application"},
    {Key::LEFT_CTRL, "LeftCtrl"},
    {Key::LEFT_SHIFT, "LeftShift"},
    {Key::LEFT_ALT, "LeftAlt"},
    {Key::LEFT_GUI, "LeftGui"},
    {Key::RIGHT_CTRL, "RightCtrl"},
    {Key::RIGHT_SHIFT, "RightShift"},
    {Key::RIGHT_ALT, "RightAlt"},
    {Key::RIGHT_GUI, "RightGui"},
}};
// clang-format on

constexpr std::array<std::string_view, MOUSE_BUTTON_COUNT> MOUSE_NAMES{"Left", "Right", "Middle", "Back", "Forward"};
constexpr std::array<std::string_view, GAMEPAD_BUTTON_COUNT> GAMEPAD_BUTTON_NAMES{
    "South",      "East",         "West",          "North",  "Back",     "Guide",    "Start",    "LeftStick",
    "RightStick", "LeftShoulder", "RightShoulder", "DpadUp", "DpadDown", "DpadLeft", "DpadRight"};
constexpr std::array<std::string_view, GAMEPAD_AXIS_COUNT> GAMEPAD_AXIS_NAMES{"LeftX",  "LeftY",       "RightX",
                                                                              "RightY", "LeftTrigger", "RightTrigger"};

constexpr std::string_view MOUSE_PREFIX = "Mouse.";
constexpr std::string_view GAMEPAD_PREFIX = "Gamepad.";
constexpr std::string_view KEY_CODE_PREFIX = "Key#";
constexpr int HEXADECIMAL = 16;

// `text` starts with `prefix`, letters in any case; the rest goes to `rest`.
[[nodiscard]] bool strip_prefix(std::string_view text, std::string_view prefix, std::string_view& rest) {
    if (!ids::starts_with_ignoring_case(text, prefix)) {
        return false;
    }

    rest = text.substr(prefix.size());
    return true;
}

template <std::size_t Count>
[[nodiscard]] std::optional<std::size_t> find_name(const std::array<std::string_view, Count>& names,
                                                   std::string_view name) {
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (ids::equal_ignoring_case(names[index], name)) {
            return index;
        }
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<Control> key_named(std::string_view name) {
    for (const KeyName& entry : KEY_NAMES) {
        if (ids::equal_ignoring_case(entry.name, name)) {
            return entry.key;
        }
    }

    std::string_view code;
    if (!strip_prefix(name, KEY_CODE_PREFIX, code) || code.size() != 2) {
        return std::nullopt;
    }

    std::uint8_t value = 0;
    const char* const last = std::to_address(code.end());
    const auto [end, error] = std::from_chars(std::to_address(code.begin()), last, value, HEXADECIMAL);

    if (error != std::errc{} || end != last) {
        return std::nullopt;
    }

    return static_cast<Key>(value);
}

[[nodiscard]] std::optional<Control> gamepad_control_named(std::string_view name) {
    if (const auto button = find_name(GAMEPAD_BUTTON_NAMES, name)) {
        return static_cast<GamepadButton>(*button);
    }

    if (name.empty()) {
        return std::nullopt;
    }

    const char direction = name.back();
    if (direction != '-' && direction != '+') {
        return std::nullopt;
    }

    const auto axis = find_name(GAMEPAD_AXIS_NAMES, name.substr(0, name.size() - 1));
    if (!axis) {
        return std::nullopt;
    }

    return Control::axis(static_cast<GamepadAxis>(*axis), direction == '+');
}

}  // namespace

std::string control_name(Control control) {
    switch (control.kind()) {
    case ControlKind::KEY:
        for (const KeyName& entry : KEY_NAMES) {
            if (entry.key == control.key()) {
                return std::string(entry.name);
            }
        }

        return std::format("{}{:02X}", KEY_CODE_PREFIX, control.code());
    case ControlKind::MOUSE_BUTTON:
        return std::format("{}{}", MOUSE_PREFIX, MOUSE_NAMES[control.code()]);
    case ControlKind::GAMEPAD_BUTTON:
        return std::format("{}{}", GAMEPAD_PREFIX, GAMEPAD_BUTTON_NAMES[control.code()]);
    case ControlKind::GAMEPAD_AXIS_NEGATIVE:
        return std::format("{}{}-", GAMEPAD_PREFIX, GAMEPAD_AXIS_NAMES[control.code()]);
    default:  // GAMEPAD_AXIS_POSITIVE
        return std::format("{}{}+", GAMEPAD_PREFIX, GAMEPAD_AXIS_NAMES[control.code()]);
    }
}

std::optional<Control> control_named(std::string_view name) {
    std::string_view rest;
    if (strip_prefix(name, MOUSE_PREFIX, rest)) {
        if (const auto button = find_name(MOUSE_NAMES, rest)) {
            return static_cast<MouseButton>(*button);
        }

        return std::nullopt;
    }

    if (strip_prefix(name, GAMEPAD_PREFIX, rest)) {
        return gamepad_control_named(rest);
    }

    return key_named(name);
}

}  // namespace wh::controls
