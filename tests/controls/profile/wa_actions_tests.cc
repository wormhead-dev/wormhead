// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/wa_actions.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

using namespace wh::controls;

TEST_CASE("WA.exe's numbers name their actions") {
    CHECK(action_of_wa(1) == Action::NEXT_WORM);
    CHECK(action_of_wa(2) == Action::FIRE);
    CHECK(action_of_wa(3) == Action::JUMP);
    CHECK(action_of_wa(4) == Action::JUMP);
    CHECK(action_of_wa(10) == Action::AIM_HOLD);
    CHECK(action_of_wa(13) == Action::CAMERA_LOCK);
    CHECK(action_of_wa(54) == Action::MINIMIZE);
    CHECK(action_of_wa(55) == Action::WEAPON_SETTING_0);
    CHECK(action_of_wa(65) == Action::WEAPON_SETTING_10);
    CHECK(action_of_wa(66) == Action::WEAPON_GROUP_0);
    CHECK(action_of_wa(78) == Action::WEAPON_GROUP_12);
    CHECK(action_of_wa(81) == Action::CHAT_TARGET_1);
    CHECK(action_of_wa(109) == Action::REPLAY_SPEED_9);
    CHECK(action_of_wa(110) == Action::CAMERA_SCROLL_LOCK);
    CHECK(action_of_wa(111) == Action::CURSOR_FAST);
}

TEST_CASE("WA.exe's unbound numbers and numbers outside 1..111 name nothing") {
    for (const std::int32_t number : {-1, 0, 27, 28, 29, 30, 36, 42, 43, 44, 112, 1000}) {
        CHECK_FALSE(action_of_wa(number).has_value());
    }
}

TEST_CASE("every action of WA.exe's has a number that names it back") {
    for (std::size_t index = 0; index < std::to_underlying(Action::POINTER_PRIMARY); ++index) {
        const auto action = static_cast<Action>(index);
        CAPTURE(action_name(action));
        CHECK(action_of_wa(wa_action_of(action).value()) == action);
    }

    CHECK(wa_action_of(Action::JUMP) == 4);
}

TEST_CASE("wh-controls's own actions have no WA.exe number") {
    for (std::size_t index = std::to_underlying(Action::POINTER_PRIMARY); index < ACTION_COUNT; ++index) {
        CHECK_FALSE(wa_action_of(static_cast<Action>(index)).has_value());
    }
}
