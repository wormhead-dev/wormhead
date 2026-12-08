// SPDX-License-Identifier: GPL-3.0-or-later
#include <rml_names.hh>

#include <wh/sdl/window/cursor.hh>
#include <wh/ui/input.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <RmlUi/Core/Input.h>

#include <utility>

using wh::rmlui::cursor_shape;
using wh::rmlui::rml_button;
using wh::rmlui::rml_key;
using wh::rmlui::rml_modifiers;
using wh::sdl::CursorShape;
using wh::ui::Key;
using wh::ui::Modifiers;
using wh::ui::PointerButton;
using wh::ui::UIAction;

namespace input = Rml::Input;

TEST_CASE("each of the interface's keys is RmlUi's", "[ui]") {
    const auto [key, rml] =
        GENERATE(std::pair(Key::UP, input::KI_UP), std::pair(Key::DOWN, input::KI_DOWN),
                 std::pair(Key::LEFT, input::KI_LEFT), std::pair(Key::RIGHT, input::KI_RIGHT),
                 std::pair(Key::HOME, input::KI_HOME), std::pair(Key::END, input::KI_END),
                 std::pair(Key::PAGE_UP, input::KI_PRIOR), std::pair(Key::PAGE_DOWN, input::KI_NEXT),
                 std::pair(Key::RETURN, input::KI_RETURN), std::pair(Key::TAB, input::KI_TAB),
                 std::pair(Key::SPACE, input::KI_SPACE), std::pair(Key::BACKSPACE, input::KI_BACK),
                 std::pair(Key::DELETE, input::KI_DELETE), std::pair(Key::ESCAPE, input::KI_ESCAPE),
                 std::pair(Key::A, input::KI_A), std::pair(Key::C, input::KI_C), std::pair(Key::V, input::KI_V),
                 std::pair(Key::X, input::KI_X), std::pair(Key::Q, input::KI_Q), std::pair(Key::E, input::KI_E),
                 std::pair(Key::F5, input::KI_F5), std::pair(Key::F6, input::KI_F6), std::pair(Key::F7, input::KI_F7));
    CAPTURE(std::to_underlying(key));
    CHECK(rml_key(key) == rml);
}

TEST_CASE("the actions are the arrows and Return, which RmlUi moves the focus and presses by", "[ui]") {
    CHECK(rml_key(UIAction::UP) == input::KI_UP);
    CHECK(rml_key(UIAction::DOWN) == input::KI_DOWN);
    CHECK(rml_key(UIAction::LEFT) == input::KI_LEFT);
    CHECK(rml_key(UIAction::RIGHT) == input::KI_RIGHT);
    CHECK(rml_key(UIAction::ACCEPT) == input::KI_RETURN);
}

TEST_CASE("the page's extra actions are F5's, F6's and F7's", "[ui]") {
    CHECK(rml_key(UIAction::EXTRA) == input::KI_F5);
    CHECK(rml_key(UIAction::ALTERNATE) == input::KI_F6);
    CHECK(rml_key(UIAction::MENU) == input::KI_F7);
}

TEST_CASE("going back, the tabs and the sections are no key of RmlUi's", "[ui]") {
    CHECK(rml_key(UIAction::BACK) == input::KI_UNKNOWN);
    CHECK(rml_key(UIAction::PREVIOUS_TAB) == input::KI_UNKNOWN);
    CHECK(rml_key(UIAction::NEXT_TAB) == input::KI_UNKNOWN);
    CHECK(rml_key(UIAction::PREVIOUS_SECTION) == input::KI_UNKNOWN);
    CHECK(rml_key(UIAction::NEXT_SECTION) == input::KI_UNKNOWN);
}

TEST_CASE("the modifiers held become RmlUi's flags", "[ui]") {
    CHECK(rml_modifiers(Modifiers{}) == 0);
    CHECK(rml_modifiers(Modifiers{.ctrl = true}) == input::KM_CTRL);
    CHECK(rml_modifiers(Modifiers{.shift = true, .alt = true}) == (input::KM_SHIFT | input::KM_ALT));
}

TEST_CASE("pointer buttons are RmlUi's numbers for them", "[ui]") {
    CHECK(rml_button(PointerButton::LEFT) == 0);
    CHECK(rml_button(PointerButton::RIGHT) == 1);
    CHECK(rml_button(PointerButton::MIDDLE) == 2);
    CHECK(rml_button(PointerButton::BACK) == 3);
    CHECK(rml_button(PointerButton::FORWARD) == 4);
}

TEST_CASE("RCSS's cursor names pick the system's cursors", "[ui]") {
    CHECK(cursor_shape("pointer") == CursorShape::POINTER);
    CHECK(cursor_shape("text") == CursorShape::TEXT);
    CHECK(cursor_shape("move") == CursorShape::MOVE);
    CHECK(cursor_shape("rmlui-scroll-up") == CursorShape::MOVE);
    CHECK(cursor_shape("resize") == CursorShape::RESIZE);
    CHECK(cursor_shape("cross") == CursorShape::CROSS);
    CHECK(cursor_shape("unavailable") == CursorShape::UNAVAILABLE);
    CHECK(cursor_shape("wait") == CursorShape::WAIT);
    CHECK(cursor_shape("arrow") == CursorShape::ARROW);
    CHECK(cursor_shape("") == CursorShape::ARROW);
    CHECK(cursor_shape("no-such-cursor") == CursorShape::ARROW);
}
