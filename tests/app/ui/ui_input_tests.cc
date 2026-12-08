// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/events.hh>
#include <wh/ui/input.hh>
#include <wh/ui/ui_input.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <cstdint>
#include <utility>
#include <vector>

using wh::ui::ActionChanged;
using wh::ui::Event;
using wh::ui::Key;
using wh::ui::KeyChanged;
using wh::ui::PointerButton;
using wh::ui::PointerButtonChanged;
using wh::ui::PointerLeft;
using wh::ui::PointerMoved;
using wh::ui::PointerWheel;
using wh::ui::TextTyped;
using wh::ui::UIAction;
using wh::ui::UIInput;

namespace sdl = wh::sdl;

namespace {

constexpr std::uint64_t START = 1000;
constexpr std::uint64_t DELAY = UIInput::REPEAT_DELAY;
constexpr std::uint64_t INTERVAL = UIInput::REPEAT_INTERVAL;

using Events = std::vector<Event>;

sdl::KeyChanged sdl_key(SDL_Scancode scancode, SDL_Keycode keycode, bool is_down = true,
                        const sdl::Modifiers& held = {}) {
    return {.key = scancode, .layout_key = keycode, .down = is_down, .modifiers = held};
}

Event down(UIAction action) { return ActionChanged{.action = action, .down = true}; }

Event up(UIAction action) { return ActionChanged{.action = action, .down = false}; }

ActionChanged repeated(UIAction action) { return {.action = action, .down = true}; }

sdl::GamepadButtonChanged button(SDL_GamepadButton pressed, bool is_down, std::uint8_t gamepad = 0) {
    return {.gamepad = gamepad, .button = pressed, .down = is_down};
}

sdl::GamepadAxisMoved axis(SDL_GamepadAxis moved, std::int16_t value, std::uint8_t gamepad = 0) {
    return {.gamepad = gamepad, .axis = moved, .value = value};
}

}  // namespace

TEST_CASE("the keys the pages react to are theirs, by the key the layout names", "[ui-input]") {
    const auto [keycode, key] = GENERATE(
        std::pair(SDLK_UP, Key::UP), std::pair(SDLK_DOWN, Key::DOWN), std::pair(SDLK_LEFT, Key::LEFT),
        std::pair(SDLK_RIGHT, Key::RIGHT), std::pair(SDLK_HOME, Key::HOME), std::pair(SDLK_END, Key::END),
        std::pair(SDLK_PAGEUP, Key::PAGE_UP), std::pair(SDLK_PAGEDOWN, Key::PAGE_DOWN),
        std::pair(SDLK_RETURN, Key::RETURN), std::pair(SDLK_KP_ENTER, Key::RETURN), std::pair(SDLK_TAB, Key::TAB),
        std::pair(SDLK_SPACE, Key::SPACE), std::pair(SDLK_BACKSPACE, Key::BACKSPACE),
        std::pair(SDLK_DELETE, Key::DELETE), std::pair(SDLK_ESCAPE, Key::ESCAPE), std::pair(SDLK_A, Key::A),
        std::pair(SDLK_C, Key::C), std::pair(SDLK_V, Key::V), std::pair(SDLK_X, Key::X), std::pair(SDLK_Q, Key::Q),
        std::pair(SDLK_E, Key::E), std::pair(SDLK_F5, Key::F5), std::pair(SDLK_F6, Key::F6),
        std::pair(SDLK_F7, Key::F7));
    CAPTURE(keycode);
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_UNKNOWN, keycode)) == Events{KeyChanged{.key = key, .down = true}});
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_UNKNOWN, keycode, false)) ==
          Events{KeyChanged{.key = key, .down = false}});
}

TEST_CASE("a shortcut's letter is where the layout has it", "[ui-input]") {
    // AZERTY's A is where QWERTY has Q, its Q where QWERTY has A, and its Z
    // where QWERTY has W.
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_Q, SDLK_A)) == Events{KeyChanged{.key = Key::A, .down = true}});
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_A, SDLK_Q)) == Events{KeyChanged{.key = Key::Q, .down = true}});
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_W, SDLK_Z)).empty());
}

TEST_CASE("the keys the pages don't react to are nothing to them", "[ui-input]") {
    const SDL_Keycode keycode = GENERATE(SDLK_F1, SDLK_B, SDLK_1, SDLK_LSHIFT, SDLK_KP_5, SDLK_UNKNOWN);
    CAPTURE(keycode);
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_UNKNOWN, keycode)).empty());
}

TEST_CASE("without Num Lock the keypad moves the caret, with it it types", "[ui-input]") {
    const auto [keycode, key] =
        GENERATE(std::pair(SDLK_KP_8, Key::UP), std::pair(SDLK_KP_2, Key::DOWN), std::pair(SDLK_KP_4, Key::LEFT),
                 std::pair(SDLK_KP_6, Key::RIGHT), std::pair(SDLK_KP_7, Key::HOME), std::pair(SDLK_KP_1, Key::END),
                 std::pair(SDLK_KP_9, Key::PAGE_UP), std::pair(SDLK_KP_3, Key::PAGE_DOWN),
                 std::pair(SDLK_KP_PERIOD, Key::DELETE));
    CAPTURE(keycode);
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_UNKNOWN, keycode)) == Events{KeyChanged{.key = key, .down = true}});
    // The digit comes as text.
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_UNKNOWN, keycode, true, {.num_lock = true})).empty());
}

TEST_CASE("a key held down says its presses are repeats", "[ui-input]") {
    sdl::KeyChanged held = sdl_key(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    held.repeat = true;
    CHECK(UIInput::apply(held) == Events{KeyChanged{.key = Key::PAGE_DOWN, .down = true, .repeat = true}});
}

TEST_CASE("Shift, Ctrl and Alt go with a key, the locks and the system key don't", "[ui-input]") {
    const sdl::Modifiers held{
        .shift = true, .ctrl = true, .alt = true, .gui = true, .caps_lock = true, .scroll_lock = true};
    CHECK(UIInput::apply(sdl_key(SDL_SCANCODE_C, SDLK_C, true, held)) ==
          Events{KeyChanged{.key = Key::C, .down = true, .modifiers = {.shift = true, .ctrl = true, .alt = true}}});
}

TEST_CASE("typed text is text, and the mouse is the pointer", "[ui-input]") {
    CHECK(UIInput::apply(sdl::TextTyped{.text = "z\xC5\x82"}) == Events{TextTyped{.text = "z\xC5\x82"}});
    CHECK(UIInput::apply(sdl::MouseMoved{.x = 3.0F, .y = 4.0F, .dx = 1.0F, .dy = 1.0F, .modifiers = {.ctrl = true}}) ==
          Events{PointerMoved{.x = 3.0F, .y = 4.0F, .modifiers = {.ctrl = true}}});
    CHECK(UIInput::apply(sdl::MouseWheel{.x = 0.5F, .y = -2.5F, .notches_x = 0, .notches_y = -2}) ==
          Events{PointerWheel{.x = 0.5F, .y = -2.5F}});
    CHECK(UIInput::apply(sdl::MouseLeft{}) == Events{PointerLeft{}});
}

TEST_CASE("each mouse button is a pointer button, with where it was pressed", "[ui-input]") {
    const auto [number, pointer] =
        GENERATE(std::pair(SDL_BUTTON_LEFT, PointerButton::LEFT), std::pair(SDL_BUTTON_RIGHT, PointerButton::RIGHT),
                 std::pair(SDL_BUTTON_MIDDLE, PointerButton::MIDDLE), std::pair(SDL_BUTTON_X1, PointerButton::BACK),
                 std::pair(SDL_BUTTON_X2, PointerButton::FORWARD));
    CAPTURE(number);
    const sdl::MouseButtonChanged pressed{.button = static_cast<std::uint8_t>(number),
                                          .down = true,
                                          .x = 10.0F,
                                          .y = 20.0F,
                                          .modifiers = {.shift = true}};
    CHECK(UIInput::apply(pressed) ==
          Events{PointerButtonChanged{
              .button = pointer, .down = true, .x = 10.0F, .y = 20.0F, .modifiers = {.shift = true}}});
}

TEST_CASE("a mouse's extra buttons are nothing to the pages", "[ui-input]") {
    constexpr std::uint8_t PAST_X2 = SDL_BUTTON_X2 + 1;
    CHECK(UIInput::apply(sdl::MouseButtonChanged{.button = PAST_X2, .down = true}).empty());
}

TEST_CASE(
    "the d-pad is the directions, South accepts, East goes back, the shoulders go through the tabs, and North, "
    "West and Menu are the page's extra actions",
    "[ui-input]") {
    const auto [pressed, action] = GENERATE(
        std::pair(SDL_GAMEPAD_BUTTON_DPAD_UP, UIAction::UP), std::pair(SDL_GAMEPAD_BUTTON_DPAD_DOWN, UIAction::DOWN),
        std::pair(SDL_GAMEPAD_BUTTON_DPAD_LEFT, UIAction::LEFT),
        std::pair(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, UIAction::RIGHT),
        std::pair(SDL_GAMEPAD_BUTTON_SOUTH, UIAction::ACCEPT), std::pair(SDL_GAMEPAD_BUTTON_EAST, UIAction::BACK),
        std::pair(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, UIAction::PREVIOUS_TAB),
        std::pair(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, UIAction::NEXT_TAB),
        std::pair(SDL_GAMEPAD_BUTTON_NORTH, UIAction::EXTRA), std::pair(SDL_GAMEPAD_BUTTON_WEST, UIAction::ALTERNATE),
        std::pair(SDL_GAMEPAD_BUTTON_START, UIAction::MENU));
    CAPTURE(pressed);
    UIInput input;
    CHECK(input.apply(button(pressed, true)) == Events{down(action)});
    CHECK(input.apply(button(pressed, false)) == Events{up(action)});
}

TEST_CASE("the gamepad buttons the pages have no use for are no actions", "[ui-input]") {
    const SDL_GamepadButton pressed =
        GENERATE(SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_LEFT_STICK,
                 SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_MISC1, SDL_GAMEPAD_BUTTON_TOUCHPAD);
    CAPTURE(pressed);
    UIInput input;
    CHECK(input.apply(button(pressed, true)).empty());
    CHECK(input.apply(button(pressed, false)).empty());
}

TEST_CASE("an action is down while any gamepad holds it", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, true, 0)) == Events{down(UIAction::ACCEPT)});
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, true, 1)).empty());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, false, 0)).empty());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, false, 1)) == Events{up(UIAction::ACCEPT)});
}

TEST_CASE("the left stick past half way is a direction", "[ui-input]") {
    UIInput input;

    SECTION("each way") {
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, -16384)) == Events{down(UIAction::LEFT)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, -16383)) == Events{up(UIAction::LEFT)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, 16384)) == Events{down(UIAction::RIGHT)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, 0)) == Events{up(UIAction::RIGHT)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, -32768)) == Events{down(UIAction::UP)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 32767)) == Events{up(UIAction::UP), down(UIAction::DOWN)});
    }

    SECTION("moving on past half way changes nothing") {
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 20000)) == Events{down(UIAction::DOWN)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 30000)).empty());
    }

    SECTION("the right stick pushed left or right holds the previous or next value, and up or down nothing") {
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHTX, 32767)) == Events{down(UIAction::NEXT_VALUE)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHTX, -32768)) ==
              Events{up(UIAction::NEXT_VALUE), down(UIAction::PREVIOUS_VALUE)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHTX, 0)) == Events{up(UIAction::PREVIOUS_VALUE)});
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHTY, 32767)).empty());
        CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHTY, -32768)).empty());
    }
}

TEST_CASE("a trigger pulled half way goes through a page's sections", "[ui-input]") {
    const auto [pulled, action] = GENERATE(std::pair(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, UIAction::PREVIOUS_SECTION),
                                           std::pair(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, UIAction::NEXT_SECTION));
    CAPTURE(pulled);
    UIInput input;

    SECTION("pulled less than half way, it's not held") {
        CHECK(input.apply(axis(pulled, UIInput::TRIGGER_THRESHOLD - 1)).empty());
    }

    SECTION("pulled half way, it's held until it's let go past half way") {
        CHECK(input.apply(axis(pulled, UIInput::TRIGGER_THRESHOLD)) == Events{down(action)});
        CHECK(input.apply(axis(pulled, 32767)).empty());
        CHECK(input.apply(axis(pulled, UIInput::TRIGGER_THRESHOLD - 1)) == Events{up(action)});
        CHECK(input.apply(axis(pulled, 0)).empty());
    }

    SECTION("two gamepads hold it together") {
        CHECK(input.apply(axis(pulled, 32767, 0)) == Events{down(action)});
        CHECK(input.apply(axis(pulled, 32767, 1)).empty());
        CHECK(input.apply(axis(pulled, 0, 0)).empty());
        CHECK(input.apply(axis(pulled, 0, 1)) == Events{up(action)});
    }

    SECTION("a removed gamepad lets go of it") {
        CHECK(input.apply(axis(pulled, 32767)) == Events{down(action)});
        CHECK(input.apply(sdl::GamepadConnected{.gamepad = 0, .connected = false}) == Events{up(action)});
    }

    SECTION("it never repeats") {
        CHECK(input.apply(axis(pulled, 32767)) == Events{down(action)});
        CHECK_FALSE(input.repeat(START).has_value());
        CHECK_FALSE(input.repeat(START + 10000).has_value());
    }
}

TEST_CASE("a trigger and the stick hold their own actions", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, 32767)) == Events{down(UIAction::RIGHT)});
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767)) == Events{down(UIAction::NEXT_SECTION)});
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0)) == Events{up(UIAction::NEXT_SECTION)});
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, 0)) == Events{up(UIAction::RIGHT)});
}

TEST_CASE("a gamepad past the last slot pulls no trigger", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767, 8)).empty());
}

TEST_CASE("the d-pad and the stick hold a direction together", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true)) == Events{down(UIAction::DOWN)});
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 32767)).empty());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false)).empty());
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 0)) == Events{up(UIAction::DOWN)});
}

TEST_CASE("a removed gamepad lets go of what it held, and only that", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, true, 0)) == Events{down(UIAction::ACCEPT)});
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, -32768, 0)) == Events{down(UIAction::LEFT)});
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_UP, true, 1)) == Events{down(UIAction::UP)});

    CHECK(input.apply(sdl::GamepadConnected{.gamepad = 0, .connected = true}).empty());
    CHECK(input.apply(sdl::GamepadConnected{.gamepad = 0, .connected = false}) ==
          Events{up(UIAction::LEFT), up(UIAction::ACCEPT)});
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_UP, false, 1)) == Events{up(UIAction::UP)});
}

TEST_CASE("a gamepad past the last slot is no actions", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_SOUTH, true, 8)).empty());
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTX, 32767, 8)).empty());
    CHECK(input.apply(sdl::GamepadConnected{.gamepad = 8, .connected = false}).empty());
}

TEST_CASE("a held direction repeats after the delay, then at the interval", "[ui-input]") {
    UIInput input;
    CHECK_FALSE(input.repeat(START).has_value());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true)) == Events{down(UIAction::RIGHT)});

    // The count starts at the first call after the press.
    const std::uint64_t counted = START + (10 * DELAY);
    CHECK_FALSE(input.repeat(counted).has_value());
    CHECK_FALSE(input.repeat(counted + DELAY - 1).has_value());
    CHECK(input.repeat(counted + DELAY) == repeated(UIAction::RIGHT));
    CHECK_FALSE(input.repeat(counted + DELAY + INTERVAL - 1).has_value());
    CHECK(input.repeat(counted + DELAY + INTERVAL) == repeated(UIAction::RIGHT));
    // A late frame gets one repeat, and the next comes an interval after it.
    const std::uint64_t late = counted + DELAY + (10 * INTERVAL);
    CHECK(input.repeat(late) == repeated(UIAction::RIGHT));
    CHECK_FALSE(input.repeat(late + INTERVAL - 1).has_value());
    CHECK(input.repeat(late + INTERVAL) == repeated(UIAction::RIGHT));

    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false)) == Events{up(UIAction::RIGHT)});
    CHECK_FALSE(input.repeat(late + (10 * DELAY)).has_value());
}

TEST_CASE("the direction pressed last is the one that repeats, from its press", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 32767)) == Events{down(UIAction::DOWN)});
    CHECK_FALSE(input.repeat(START).has_value());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_LEFT, true)) == Events{down(UIAction::LEFT)});
    // Down would repeat at START + DELAY; left's count starts here.
    const std::uint64_t left_counted = START + INTERVAL;
    CHECK_FALSE(input.repeat(left_counted).has_value());
    CHECK_FALSE(input.repeat(left_counted + DELAY - 1).has_value());
    CHECK(input.repeat(left_counted + DELAY) == repeated(UIAction::LEFT));

    // Letting go of the other direction leaves the repeat going.
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 0)) == Events{up(UIAction::DOWN)});
    CHECK(input.repeat(left_counted + DELAY + INTERVAL) == repeated(UIAction::LEFT));

    // A direction held on by another control keeps repeating.
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 32767)) == Events{down(UIAction::DOWN)});
    const std::uint64_t down_counted = left_counted + DELAY + (2 * INTERVAL);
    CHECK_FALSE(input.repeat(down_counted).has_value());
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true)).empty());
    CHECK(input.apply(axis(SDL_GAMEPAD_AXIS_LEFTY, 0)).empty());
    CHECK(input.repeat(down_counted + DELAY) == repeated(UIAction::DOWN));

    // Letting go of the one repeating stops it, though another is held.
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false)) == Events{up(UIAction::DOWN)});
    CHECK_FALSE(input.repeat(down_counted + (10 * DELAY)).has_value());
}

TEST_CASE("a stopped repeat waits for the next direction pressed", "[ui-input]") {
    UIInput input;
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_UP, true)) == Events{down(UIAction::UP)});
    CHECK_FALSE(input.repeat(START).has_value());
    input.stop_repeat();
    CHECK_FALSE(input.repeat(START + 10000).has_value());

    // The next direction pressed repeats, from its press.
    CHECK(input.apply(button(SDL_GAMEPAD_BUTTON_DPAD_LEFT, true)) == Events{down(UIAction::LEFT)});
    CHECK_FALSE(input.repeat(START + 20000).has_value());
    CHECK(input.repeat(START + 20000 + DELAY) == repeated(UIAction::LEFT));
}

TEST_CASE("accepting, going back, the tabs and the page's extra actions never repeat", "[ui-input]") {
    const auto [pressed, action] = GENERATE(
        std::pair(SDL_GAMEPAD_BUTTON_SOUTH, UIAction::ACCEPT), std::pair(SDL_GAMEPAD_BUTTON_EAST, UIAction::BACK),
        std::pair(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, UIAction::PREVIOUS_TAB),
        std::pair(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, UIAction::NEXT_TAB),
        std::pair(SDL_GAMEPAD_BUTTON_NORTH, UIAction::EXTRA), std::pair(SDL_GAMEPAD_BUTTON_WEST, UIAction::ALTERNATE),
        std::pair(SDL_GAMEPAD_BUTTON_START, UIAction::MENU));
    CAPTURE(pressed);
    UIInput input;
    CHECK(input.apply(button(pressed, true)) == Events{down(action)});
    CHECK_FALSE(input.repeat(START).has_value());
    CHECK_FALSE(input.repeat(START + 10000).has_value());
}
