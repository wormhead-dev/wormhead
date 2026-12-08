// SPDX-License-Identifier: GPL-3.0-or-later
// The store slots of the saved teams, as WA.exe's team store gives them for
// a run of the game.
#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/team_slots.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

using wh::game::TeamSlots;

TEST_CASE("a team's slot is its place in the file as the game reads it", "[team-slots]") {
    TeamSlots slots;
    // Before any read, too.
    CHECK(slots.slot(4) == 4);
    slots.read(3);
    CHECK(slots.slot(0) == 0);
    CHECK(slots.slot(2) == 2);
    CHECK(slots.place(2) == std::size_t{2});
    CHECK_FALSE(slots.place(3).has_value());
    CHECK(slots.new_place() == std::size_t{3});
}

TEST_CASE("after a delete the teams keep their slots, and a new team takes the lowest free one", "[team-slots]") {
    TeamSlots slots;
    slots.read(4);
    slots.deleted(1);
    slots.deleted(1);
    // Slots 0 and 3 in use, at the file's places 0 and 1.
    CHECK(slots.slot(1) == 3);
    CHECK(slots.place(3) == std::size_t{1});
    CHECK_FALSE(slots.place(1).has_value());

    // A new team takes slot 1, so it goes in the file after slot 0's team.
    CHECK(slots.new_place() == std::size_t{1});
    slots.added();
    CHECK(slots.slot(1) == 1);
    CHECK(slots.slot(2) == 3);
    CHECK(slots.new_place() == std::size_t{2});

    // The file read again, its teams take slots 0 on.
    slots.read(3);
    CHECK(slots.slot(2) == 2);

    // A delete past the end changes nothing.
    const TeamSlots before = slots;
    slots.deleted(3);
    CHECK(slots == before);
}

TEST_CASE("no new team goes in once all 32 slots are in use", "[team-slots]") {
    TeamSlots slots;
    slots.read(wh::assets::MAX_STORED_TEAMS);
    CHECK_FALSE(slots.new_place().has_value());
    const TeamSlots before = slots;
    slots.added();
    CHECK(slots == before);

    slots.deleted(0);
    CHECK(slots.new_place() == std::size_t{0});
}
