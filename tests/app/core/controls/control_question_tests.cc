// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_asked.hh>
#include <controls/control_question.hh>
#include <controls/control_rows.hh>

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/modifier.hh>
#include <wh/controls/actions/trigger.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/profile/default_bindings.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <optional>
#include <tuple>
#include <utility>

using wh::app::ControlAnswer;
using wh::app::ControlAsked;
using wh::app::ControlDevice;
using wh::app::ControlQuestion;
using wh::controls::Action;
using wh::controls::BindingSet;
using wh::controls::Control;
using wh::controls::GamepadAxis;
using wh::controls::GamepadButton;
using wh::controls::Key;
using wh::controls::Modifier;
using wh::controls::MouseButton;
using wh::controls::Trigger;

namespace {

// The Controls rows' Walk left, Fire, Pick and aim at, and the view's.
constexpr std::size_t WALK_LEFT = 0;
constexpr std::size_t FIRE = 6;
constexpr std::size_t PICK = 9;
constexpr std::size_t MOVE_VIEW = 18;
// The screen's Detail level and Energy bars.
constexpr std::size_t DETAIL_LEVEL = 25;
constexpr std::size_t ENERGY_BARS = 28;

ControlQuestion asking(ControlDevice device) {
    ControlQuestion question;
    question.ask(ControlAsked{.row = FIRE, .device = device});
    return question;
}

}  // namespace

TEST_CASE("a control question binds the row asked to the control pressed, and asks no more", "[app]") {
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question = asking(ControlDevice::KEYBOARD);
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::FIRE).front().control == Control(Key::G));
    CHECK_FALSE(question.asked().has_value());

    // Asked no more, a press is no answer.
    const BindingSet bound = bindings;
    CHECK(question.answer(Key::H, bindings) == ControlAnswer::NONE);
    CHECK(bindings == bound);
}

TEST_CASE("a control question keeps asking past no control and a control the row may not take", "[app]") {
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question = asking(ControlDevice::GAMEPAD);
    CHECK(question.answer(std::nullopt, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::REFUSED);
    CHECK(question.answer(GamepadButton::GUIDE, bindings) == ControlAnswer::REFUSED);
    CHECK(bindings == defaults);
    CHECK(question.asked() == ControlAsked{.row = FIRE, .device = ControlDevice::GAMEPAD});
}

TEST_CASE("Escape and the left button leave a control question's row as it was, and for the gamepad's column any click",
          "[app]") {
    const auto [cancel, device] = GENERATE(std::pair(Control(Key::ESCAPE), ControlDevice::KEYBOARD),
                                           std::pair(Control(MouseButton::LEFT), ControlDevice::KEYBOARD),
                                           std::pair(Control(Key::ESCAPE), ControlDevice::GAMEPAD),
                                           std::pair(Control(MouseButton::LEFT), ControlDevice::GAMEPAD),
                                           std::pair(Control(MouseButton::RIGHT), ControlDevice::GAMEPAD));
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question = asking(device);
    CHECK(question.answer(cancel, bindings) == ControlAnswer::CANCELLED);
    CHECK_FALSE(question.asked().has_value());
    CHECK(bindings == defaults);
}

TEST_CASE("a control question's keys take a mouse button, and its gamepad's a trigger", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion keys = asking(ControlDevice::KEYBOARD);
    CHECK(keys.answer(MouseButton::MIDDLE, bindings) == ControlAnswer::REFUSED);
    CHECK(keys.answer(MouseButton::BACK, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::FIRE).front().control == Control(MouseButton::BACK));
    ControlQuestion pad = asking(ControlDevice::GAMEPAD);
    CHECK(pad.answer(Control::axis(GamepadAxis::LEFT_TRIGGER, true), bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::FIRE).back().control == Control::axis(GamepadAxis::LEFT_TRIGGER, true));
}

TEST_CASE("a control question cancelled asks no more", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question = asking(ControlDevice::KEYBOARD);
    question.cancel();
    CHECK_FALSE(question.asked().has_value());
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::NONE);
}

TEST_CASE("the stick or trigger that answered a control question is held until it is let go", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question = asking(ControlDevice::GAMEPAD);
    CHECK_FALSE(question.holds(GamepadAxis::LEFT_X, true));
    CHECK(question.answer(Control::axis(GamepadAxis::LEFT_X, false), bindings) == ControlAnswer::BOUND);
    // Held while pushed, the other axes not.
    CHECK(question.holds(GamepadAxis::LEFT_X, true));
    CHECK_FALSE(question.holds(GamepadAxis::LEFT_Y, true));
    CHECK(question.holds(GamepadAxis::LEFT_X, true));
    // Let go, it is the pages' again.
    CHECK_FALSE(question.holds(GamepadAxis::LEFT_X, false));
    CHECK_FALSE(question.holds(GamepadAxis::LEFT_X, true));

    // A trigger refused, as the view's row refuses it, is held too; a
    // button holds nothing.
    question.ask(ControlAsked{.row = MOVE_VIEW, .device = ControlDevice::GAMEPAD});
    CHECK(question.answer(Control::axis(GamepadAxis::RIGHT_TRIGGER, true), bindings) == ControlAnswer::REFUSED);
    CHECK(question.holds(GamepadAxis::RIGHT_TRIGGER, true));
    CHECK_FALSE(question.holds(GamepadAxis::RIGHT_TRIGGER, false));
    CHECK(question.answer(Control::axis(GamepadAxis::LEFT_Y, true), bindings) == ControlAnswer::BOUND);
    CHECK(question.holds(GamepadAxis::LEFT_Y, true));
    CHECK_FALSE(question.holds(GamepadAxis::LEFT_Y, false));
    question.ask(ControlAsked{.row = FIRE, .device = ControlDevice::GAMEPAD});
    CHECK(question.answer(GamepadButton::NORTH, bindings) == ControlAnswer::BOUND);
    CHECK_FALSE(question.holds(GamepadAxis::RIGHT_TRIGGER, true));
}

TEST_CASE("what a control question's row has already leaves it as it was, both its controls kept", "[app]") {
    // Fire's keys, Walk left's buttons, and the view's right stick.
    const auto [row, device, own] =
        GENERATE(std::tuple(FIRE, ControlDevice::KEYBOARD, Control(Key::SPACE)),
                 std::tuple(WALK_LEFT, ControlDevice::GAMEPAD, Control(GamepadButton::DPAD_LEFT)),
                 std::tuple(WALK_LEFT, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::LEFT_X, false)),
                 std::tuple(MOVE_VIEW, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::RIGHT_Y, true)));
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question;
    question.ask(ControlAsked{.row = row, .device = device});
    CHECK(question.answer(own, bindings) == ControlAnswer::CANCELLED);
    CHECK_FALSE(question.asked().has_value());
    CHECK(bindings == defaults);
}

TEST_CASE("the left button goes back on Pick and aim at's keys, after another key took them", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    REQUIRE(wh::app::bind_row(bindings, PICK, ControlDevice::KEYBOARD, Key::SPACE));
    REQUIRE(bindings.triggers(Action::POINTER_PRIMARY).front().control == Control(Key::SPACE));
    ControlQuestion question;
    question.ask(ControlAsked{.row = PICK, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(MouseButton::LEFT, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::POINTER_PRIMARY).front().control == Control(MouseButton::LEFT));
    // Its gamepad's column still backs out on it.
    question.ask(ControlAsked{.row = PICK, .device = ControlDevice::GAMEPAD});
    CHECK(question.answer(MouseButton::LEFT, bindings) == ControlAnswer::CANCELLED);
}

TEST_CASE("a screen row's question waits past Shift, Ctrl and Alt for the key they are held with", "[app]") {
    REQUIRE(wh::app::control_rows()[DETAIL_LEVEL].name == "Detail level");
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::RIGHT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::LEFT_ALT, bindings) == ControlAnswer::NONE);
    // Ctrl too: the key is held with all three.
    CHECK(question.answer(Key::LEFT_CTRL, bindings) == ControlAnswer::NONE);
    CHECK(bindings == defaults);
    CHECK(question.asked().has_value());
    CHECK(question.answer(Key::PAGE_DOWN, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::PAGE_DOWN, .shift = Modifier::DOWN, .ctrl = Modifier::DOWN, .alt = Modifier::DOWN});
    CHECK_FALSE(question.asked().has_value());

    // Asked again, nothing is held from before.
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::G, .shift = Modifier::UP, .ctrl = Modifier::UP, .alt = Modifier::UP});
}

TEST_CASE("a chat row's question waits past Ctrl for the key held with it", "[app]") {
    const std::size_t more_lines = wh::app::control_rows().size() - std::size_t{2};
    REQUIRE(wh::app::control_rows()[more_lines].name == "More chat lines");
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question;
    question.ask(ControlAsked{.row = more_lines, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_CTRL, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::PERIOD, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CHAT_MORE_LINES).front() ==
          Trigger{.control = Key::PERIOD, .shift = Modifier::UP, .ctrl = Modifier::DOWN, .alt = Modifier::UP});
}

TEST_CASE("a screen row's question takes a modifier alone when it is let go before any key", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::RIGHT_CTRL, bindings) == ControlAnswer::NONE);
    // A key not held, and no key at all, are no answer.
    CHECK(question.let_go(Key::LEFT_ALT, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(Key::G, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(std::nullopt, bindings) == ControlAnswer::NONE);
    CHECK(question.asked().has_value());
    CHECK(question.let_go(Key::RIGHT_CTRL, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() == Trigger{.control = Key::RIGHT_CTRL});
    // Asked no more, the other let go is no answer either.
    const BindingSet bound = bindings;
    CHECK(question.let_go(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(bindings == bound);
}

TEST_CASE("a screen row's question leaves the row as it was on the key it has, held as it needs", "[app]") {
    REQUIRE(wh::app::control_rows()[ENERGY_BARS].name == "Energy bars");
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question;
    question.ask(ControlAsked{.row = ENERGY_BARS, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::DELETE_FORWARD, bindings) == ControlAnswer::CANCELLED);
    CHECK(bindings == defaults);
}

TEST_CASE("a modifier answers at once for the match's rows and a screen row's gamepad column", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question = asking(ControlDevice::KEYBOARD);
    CHECK(question.answer(Key::LEFT_ALT, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::FIRE).front() == Trigger{.control = Key::LEFT_ALT});
    // Let go, it is no answer to a question asked since.
    question.ask(ControlAsked{.row = FIRE, .device = ControlDevice::KEYBOARD});
    CHECK(question.let_go(Key::LEFT_ALT, bindings) == ControlAnswer::NONE);
    question.ask(ControlAsked{.row = ENERGY_BARS, .device = ControlDevice::GAMEPAD});
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::REFUSED);
    CHECK(question.let_go(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
}

TEST_CASE("a screen row's question lets go of a modifier it refused alone, for the key after", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    // Left Alt kept for a weapon, as no row has it.
    bindings.bind(Action::WEAPON_GROUP_1, {{.control = Key::LEFT_ALT}});
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_ALT, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(Key::LEFT_ALT, bindings) == ControlAnswer::REFUSED);
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::G, .shift = Modifier::UP, .ctrl = Modifier::UP, .alt = Modifier::UP});
}

TEST_CASE("a screen row's modifier held over a key the row refuses is no answer once let go", "[app]") {
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet bindings = defaults;
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    // A weapon's key, then a gamepad's button on the keys' column.
    CHECK(question.answer(Key::F1, bindings) == ControlAnswer::REFUSED);
    CHECK(question.answer(GamepadButton::SOUTH, bindings) == ControlAnswer::REFUSED);
    CHECK(question.let_go(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(bindings == defaults);
    CHECK(question.asked().has_value());

    // With every modifier let go, one pressed and let go alone answers again.
    CHECK(question.answer(Key::LEFT_ALT, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(Key::LEFT_ALT, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() == Trigger{.control = Key::LEFT_ALT});
}

TEST_CASE("a screen row's modifiers held over a refused key stay held for the key after", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::LEFT_CTRL, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::F1, bindings) == ControlAnswer::REFUSED);
    // Ctrl let go, Shift still held: neither is alone.
    CHECK(question.let_go(Key::LEFT_CTRL, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::G, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::G, .shift = Modifier::DOWN, .ctrl = Modifier::UP, .alt = Modifier::UP});

    // Asked again, a refused key from before leaves a modifier alone again.
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::RIGHT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.answer(Key::F1, bindings) == ControlAnswer::REFUSED);
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::RIGHT_ALT, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(Key::RIGHT_ALT, bindings) == ControlAnswer::BOUND);
}

TEST_CASE("a screen row's key refused with no modifier held leaves a modifier alone after it", "[app]") {
    BindingSet bindings = wh::controls::default_bindings();
    ControlQuestion question;
    question.ask(ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(question.answer(Key::F1, bindings) == ControlAnswer::REFUSED);
    CHECK(question.answer(Key::LEFT_SHIFT, bindings) == ControlAnswer::NONE);
    CHECK(question.let_go(Key::LEFT_SHIFT, bindings) == ControlAnswer::BOUND);
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() == Trigger{.control = Key::LEFT_SHIFT});
}
