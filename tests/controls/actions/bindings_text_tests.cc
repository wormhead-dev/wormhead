// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/bindings_text.hh>
#include <wh/controls/profile/wa_bindings.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace wh::controls;

namespace {

BindingsError error_of(std::string_view text) {
    const auto parsed = parse_bindings(text);
    REQUIRE_FALSE(parsed.has_value());
    return parsed.error();
}

}  // namespace

TEST_CASE("a bindings file binds each action to its triggers in order") {
    const auto parsed = parse_bindings(
        "# my keys\n"
        "[match]\n"
        "  jump = Return, KpEnter , Gamepad.South\r\n"
        "fire=Space\n"
        "\n"
        "[ chat ]\n"
        "text_paste = Shift+NoCtrl+NoAlt+Insert, noshift+CTRL+noalt+V\n"
        "[cursor]\n"
        "cursor_fast = Gamepad.RightTrigger+, Mouse.Middle\n");
    REQUIRE(parsed.has_value());
    BindingSet expected;
    expected.bind(Action::JUMP, {{Key::RETURN}, {Key::KP_ENTER}, {GamepadButton::SOUTH}});
    expected.bind(Action::FIRE, {{Key::SPACE}});
    expected.bind(Action::TEXT_PASTE,
                  {{.control = Key::INSERT, .shift = Modifier::DOWN, .ctrl = Modifier::UP, .alt = Modifier::UP},
                   {.control = Key::V, .shift = Modifier::UP, .ctrl = Modifier::DOWN, .alt = Modifier::UP}});
    expected.bind(Action::CURSOR_FAST, {{Control::axis(GamepadAxis::RIGHT_TRIGGER, true)}, {MouseButton::MIDDLE}});
    CHECK(*parsed == expected);
}

TEST_CASE("an action with nothing after the equals sign is unbound, and so is one not named") {
    const auto parsed = parse_bindings("[match]\njump =   \n");
    REQUIRE(parsed.has_value());
    CHECK(*parsed == BindingSet{});
    CHECK(parse_bindings("") == BindingSet{});
}

TEST_CASE("a refused file says why and where") {
    CHECK(error_of("[match\n") == BindingsError{.kind = BindingsErrorKind::UNCLOSED_SECTION, .line = 1, .column = 1});
    CHECK(error_of("\n  [lobby]") == BindingsError{.kind = BindingsErrorKind::UNKNOWN_SECTION, .line = 2, .column = 4});
    CHECK(error_of("[]") == BindingsError{.kind = BindingsErrorKind::UNKNOWN_SECTION, .line = 1, .column = 2});
    CHECK(error_of("jump = Return") ==
          BindingsError{.kind = BindingsErrorKind::ACTION_BEFORE_SECTION, .line = 1, .column = 1});
    CHECK(error_of("[match]\n jump Return") ==
          BindingsError{.kind = BindingsErrorKind::MISSING_EQUALS, .line = 2, .column = 2});
    CHECK(error_of("[match]\n leap = Return") ==
          BindingsError{.kind = BindingsErrorKind::UNKNOWN_ACTION, .line = 2, .column = 2});
    CHECK(error_of("[chat]\njump = Return") ==
          BindingsError{.kind = BindingsErrorKind::ACTION_IN_OTHER_SECTION, .line = 2, .column = 1});
    CHECK(error_of("[match]\njump = Return\n[match]\nJUMP = Space") ==
          BindingsError{.kind = BindingsErrorKind::DUPLICATE_ACTION, .line = 4, .column = 1});
    CHECK(error_of("[match]\njump = Return,, Space") ==
          BindingsError{.kind = BindingsErrorKind::EMPTY_TRIGGER, .line = 2, .column = 15});
    CHECK(error_of("[match]\njump = Return,") ==
          BindingsError{.kind = BindingsErrorKind::EMPTY_TRIGGER, .line = 2, .column = 15});
    CHECK(error_of("[match]\njump = Shift+Retrun") ==
          BindingsError{.kind = BindingsErrorKind::UNKNOWN_CONTROL, .line = 2, .column = 14});
    CHECK(error_of("[match]\njump = Shift + Return") ==
          BindingsError{.kind = BindingsErrorKind::UNKNOWN_CONTROL, .line = 2, .column = 8});
    CHECK(error_of("[match]\njump = Ctrl+Shift+NoShift+Return") ==
          BindingsError{.kind = BindingsErrorKind::DUPLICATE_MODIFIER, .line = 2, .column = 19});
    CHECK(error_of("[match]\njump = Alt+Alt+Return") ==
          BindingsError{.kind = BindingsErrorKind::DUPLICATE_MODIFIER, .line = 2, .column = 12});
    CHECK(error_of("[match]\n = Return") ==
          BindingsError{.kind = BindingsErrorKind::UNKNOWN_ACTION, .line = 2, .column = 2});
}

TEST_CASE("a trigger's text puts its modifiers first") {
    CHECK(trigger_text({Key::SPACE}) == "Space");
    CHECK(trigger_text(
              {.control = Key::DELETE_FORWARD, .shift = Modifier::DOWN, .ctrl = Modifier::UP, .alt = Modifier::DOWN}) ==
          "Shift+NoCtrl+Alt+Delete");
    CHECK(trigger_text({.control = Key::V, .shift = Modifier::UP, .ctrl = Modifier::DOWN, .alt = Modifier::UP}) ==
          "NoShift+Ctrl+NoAlt+V");
}

TEST_CASE("a printed set lists every action by context and reads back as the set") {
    const BindingSet wa = wa_bindings();
    const std::string text = print_bindings(wa);
    CHECK(text.starts_with("[game]\nopen_chat = PageDown\nunknown_wa_15 = Space\n"));
    CHECK(text.contains("\n\n[match]\nnext_worm = Tab\nfire = Space\njump = Return, KpEnter\n"));
    CHECK(text.contains("text_paste = Shift+NoCtrl+NoAlt+Insert, NoShift+Ctrl+NoAlt+V\n"));
    // WA.exe's keys leave a front end's own panel's actions unbound.
    CHECK(text.contains("\n\n[panel]\npanel_left =\n"));
    CHECK(parse_bindings(text) == wa);
    CHECK(print_bindings(*parse_bindings(text)) == text);

    const std::string empty = print_bindings(BindingSet{});
    CHECK(empty.contains("\njump =\n"));
    CHECK(parse_bindings(empty) == BindingSet{});
}

TEST_CASE("one action's triggers read and print as its line has them") {
    const auto parsed = parse_triggers(" Return, Shift+Gamepad.South ,Gamepad.LeftX- ");
    REQUIRE(parsed.has_value());
    const std::vector<Trigger> expected{{Key::RETURN},
                                        {.control = GamepadButton::SOUTH, .shift = Modifier::DOWN},
                                        {Control::axis(GamepadAxis::LEFT_X, false)}};
    CHECK(parsed.value() == expected);
    CHECK(triggers_text(expected) == "Return, Shift+Gamepad.South, Gamepad.LeftX-");
    CHECK(parse_triggers(triggers_text(expected)).value() == expected);
    // Nothing is no trigger.
    CHECK(parse_triggers("  ").value().empty());
    CHECK(triggers_text({}).empty());
}

TEST_CASE("a refused list of triggers says where, on line 1") {
    const auto unknown = parse_triggers("Return, Nothing");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().kind == BindingsErrorKind::UNKNOWN_CONTROL);
    CHECK(unknown.error().line == 1);
    CHECK(unknown.error().column == 9);
    const auto empty = parse_triggers("Return,,Space");
    REQUIRE_FALSE(empty.has_value());
    CHECK(empty.error().kind == BindingsErrorKind::EMPTY_TRIGGER);
}
