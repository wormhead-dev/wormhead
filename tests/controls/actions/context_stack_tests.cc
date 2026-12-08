// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/context_stack.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>

using namespace wh::controls;

TEST_CASE("an empty stack has nothing live") {
    const ContextStack stack;
    CHECK_FALSE(stack.contains(Context::MATCH));
    CHECK_FALSE(stack.live(Context::MATCH, Key::SPACE));
}

TEST_CASE("everything is live in the full stack") {
    const ContextStack stack = ContextStack::everything();

    for (std::size_t index = 0; index < CONTEXT_COUNT; ++index) {
        CHECK(stack.contains(static_cast<Context>(index)));
        CHECK(stack.live(static_cast<Context>(index), Key::SPACE));
        CHECK(stack.live(static_cast<Context>(index), MouseButton::LEFT));
    }
}

TEST_CASE("a context that takes the keyboard leaves the mouse to those under it") {
    ContextStack stack;
    stack.push(Context::MATCH);
    stack.push(Context::CHAT, Capture::KEYBOARD);
    CHECK_FALSE(stack.live(Context::MATCH, Key::T));
    CHECK(stack.live(Context::MATCH, MouseButton::RIGHT));
    CHECK(stack.live(Context::MATCH, GamepadButton::SOUTH));
    CHECK(stack.live(Context::CHAT, Key::T));
    stack.pop(Context::CHAT);
    CHECK(stack.live(Context::MATCH, Key::T));
    CHECK_FALSE(stack.contains(Context::CHAT));
}

TEST_CASE("a context that takes everything leaves nothing to those under it") {
    ContextStack stack;
    stack.push(Context::MATCH);
    stack.push(Context::MENU, Capture::ALL);
    CHECK_FALSE(stack.live(Context::MATCH, MouseButton::LEFT));
    CHECK_FALSE(stack.live(Context::MATCH, Key::SPACE));
    CHECK(stack.live(Context::MENU, Key::ESCAPE));
}

TEST_CASE("pushing a live context moves it to the top with its new capture") {
    ContextStack stack;
    stack.push(Context::CHAT, Capture::KEYBOARD);
    stack.push(Context::MATCH);
    CHECK(stack.live(Context::MATCH, Key::A));
    stack.push(Context::CHAT, Capture::KEYBOARD);
    CHECK_FALSE(stack.live(Context::MATCH, Key::A));
    ContextStack other;
    other.push(Context::MATCH);
    other.push(Context::CHAT, Capture::KEYBOARD);
    CHECK(stack == other);
}

TEST_CASE("a context that takes its bound controls leaves the others to those under it") {
    ContextStack stack;
    stack.push(Context::MATCH);
    stack.push(Context::PANEL, Capture::BOUND);
    BindingSet bindings;
    bindings.bind(Action::PANEL_LEFT, {{Key::LEFT}});
    CHECK_FALSE(stack.live(Context::MATCH, Key::LEFT, &bindings));
    CHECK(stack.live(Context::MATCH, Key::F1, &bindings));
    CHECK(stack.live(Context::PANEL, Key::LEFT, &bindings));
    CHECK_FALSE(stack.live(Context::CHAT, Key::LEFT, &bindings));
    // Asked without the bindings, it takes nothing.
    CHECK(stack.live(Context::MATCH, Key::LEFT));
}
