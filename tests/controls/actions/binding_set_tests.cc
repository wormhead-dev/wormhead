// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/binding_set.hh>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace wh::controls;

TEST_CASE("a new set binds nothing") {
    const BindingSet set;
    CHECK(set.triggers(Action::JUMP).empty());
}

TEST_CASE("an action's triggers stay in the order they were bound and added") {
    BindingSet set;
    set.bind(Action::JUMP, {{Key::RETURN}, {GamepadButton::SOUTH}});
    set.add(Action::JUMP, {.control = Key::SPACE, .shift = Modifier::DOWN});
    const auto triggers = set.triggers(Action::JUMP);
    REQUIRE(triggers.size() == 3);
    CHECK(triggers[0].control == Control(Key::RETURN));
    CHECK(triggers[1].control == Control(GamepadButton::SOUTH));
    CHECK(triggers[2] == Trigger{.control = Key::SPACE, .shift = Modifier::DOWN});
    CHECK(set.triggers(Action::FIRE).empty());
}

TEST_CASE("rebinding replaces the list") {
    BindingSet set;
    set.bind(Action::FIRE, {{Key::SPACE}});
    BindingSet same;
    same.bind(Action::FIRE, {{Key::SPACE}});
    CHECK(set == same);
    set.bind(Action::FIRE, {{MouseButton::LEFT}});
    CHECK(set != same);
    set.bind(Action::FIRE, {});
    CHECK(set == BindingSet{});
}

TEST_CASE("a set binds a control in a context when an action of that context has it") {
    BindingSet set;
    set.bind(Action::PANEL_LEFT, {{Key::LEFT}, {GamepadButton::DPAD_LEFT}});
    set.bind(Action::WALK_LEFT, {{Key::A}});
    CHECK(set.binds(Context::PANEL, Key::LEFT));
    CHECK(set.binds(Context::PANEL, GamepadButton::DPAD_LEFT));
    CHECK_FALSE(set.binds(Context::PANEL, Key::A));
    CHECK(set.binds(Context::MATCH, Key::A));
    CHECK_FALSE(set.binds(Context::MATCH, Key::LEFT));
    // The keypad's Enter is Return's key.
    set.bind(Action::PANEL_PICK, {{Key::RETURN}});
    CHECK(set.binds(Context::PANEL, Key::KP_ENTER));
}
