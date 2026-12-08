// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/hints_page.hh>

#include <wh/sdl/input/events.hh>
#include <wh/ui/input.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using wh::app::from_pad;
using wh::sdl::GamepadConnected;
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

TEST_CASE("a gamepad's action says the gamepad was used", "[app]") {
    const bool down = GENERATE(true, false);
    CHECK(from_pad(ActionChanged{.action = UIAction::ACCEPT, .down = down}) == true);
}

TEST_CASE("a key, a mouse button and the wheel say the keyboard or the mouse was used", "[app]") {
    const Event event = GENERATE(Event{KeyChanged{.key = Key::RETURN, .down = true}},
                                 Event{PointerButtonChanged{.button = PointerButton::LEFT, .down = true}},
                                 Event{PointerWheel{.y = 1.0F}});
    CHECK(from_pad(event) == false);
}

TEST_CASE("a gamepad connected, as one there is as the app starts, says the gamepad will be used", "[app]") {
    CHECK(from_pad(GamepadConnected{.gamepad = 0, .connected = true}) == true);
    CHECK_FALSE(from_pad(GamepadConnected{.gamepad = 0, .connected = false}).has_value());
}

TEST_CASE("typed text and the pointer moving or leaving say neither", "[app]") {
    const Event event =
        GENERATE(Event{TextTyped{.text = "a"}}, Event{PointerMoved{.x = 1.0F, .y = 2.0F}}, Event{PointerLeft{}});
    CHECK_FALSE(from_pad(event).has_value());
}
