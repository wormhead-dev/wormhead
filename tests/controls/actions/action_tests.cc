// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/action.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <set>
#include <string_view>

using namespace wh::controls;

TEST_CASE("every action has its own lower-case name, which names it back") {
    std::set<std::string_view> names;

    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        const std::string_view name = action_name(action);
        CAPTURE(name);
        CHECK(names.insert(name).second);
        CHECK(name.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string_view::npos);
        CHECK(action_named(name) == action);
    }

    CHECK(action_name(Action::WALK_LEFT) == "walk_left");
    CHECK(action_name(Action::CLOSE_CHAT) == "close_chat");
}

TEST_CASE("a name no action has names nothing") {
    CHECK_FALSE(action_named("").has_value());
    CHECK_FALSE(action_named("Walk_Left").has_value());
    CHECK_FALSE(action_named("walk").has_value());
}

TEST_CASE("actions belong to their part of the game") {
    CHECK(context_of(Action::JUMP) == Context::MATCH);
    CHECK(context_of(Action::WEAPON_GROUP_12) == Context::MATCH);
    CHECK(context_of(Action::DIRECTION_LEFT) == Context::CURSOR);
    CHECK(context_of(Action::CURSOR_FAST) == Context::CURSOR);
    CHECK(context_of(Action::CAMERA_LOCK) == Context::CAMERA);
    CHECK(context_of(Action::CYCLE_WORM_LABELS) == Context::HUD);
    CHECK(context_of(Action::REPLAY_SPEED_9) == Context::REPLAY);
    CHECK(context_of(Action::TEXT_PASTE) == Context::CHAT);
    CHECK(context_of(Action::CHAT_FEWER_LINES) == Context::CHAT);
    CHECK(context_of(Action::MINIMIZE) == Context::MENU);
    CHECK(context_of(Action::UNKNOWN_WA_15) == Context::GAME);
    CHECK(context_of(Action::POINTER_SECONDARY) == Context::POINTER);
    CHECK(context_of(Action::WEAPON_SETTING_NEXT) == Context::MATCH);
    CHECK(context_of(Action::BOUNCE_TOGGLE) == Context::MATCH);
    CHECK(context_of(Action::MENU_BACK) == Context::MENU);
    CHECK(context_of(Action::PANEL_LEFT) == Context::PANEL);
    CHECK(context_of(Action::PANEL_CLOSE) == Context::PANEL);
    CHECK(action_name(Action::PANEL_PICK) == "panel_pick");
    CHECK(context_of(Action::ZOOM_IN) == Context::CAMERA);
    CHECK(context_of(Action::MOVE_VIEW) == Context::CAMERA);
    CHECK(action_name(Action::ZOOM_OUT) == "zoom_out");
}

TEST_CASE("three actions answer by WA.exe's own rules") {
    CHECK(rule_of(Action::CAMERA_LOCK) == ActionRule::CONTROL_LOCKS);
    CHECK(rule_of(Action::MINIMIZE) == ActionRule::RELEASE_KEYS);
    CHECK(rule_of(Action::CAMERA_SCROLL_LOCK) == ActionRule::LOCK_LIGHT);
    std::size_t first_trigger = 0;

    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        first_trigger += rule_of(static_cast<Action>(index)) == ActionRule::FIRST_TRIGGER ? 1U : 0U;
    }

    CHECK(first_trigger == ACTION_COUNT - 3);
}

TEST_CASE("the own panel's actions are every action of the panel's context") {
    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        CAPTURE(action_name(action));
        CHECK(std::ranges::contains(PANEL_ACTIONS, action) == (context_of(action) == Context::PANEL));
    }
}
