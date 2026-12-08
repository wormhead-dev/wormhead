// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/random_names.hh>
#include <wh/game/teams/team_edit.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string_view>

using wh::game::random_name;
using wh::game::random_names;

TEST_CASE("each random name is a worm's name the editor saves, and no two are the same", "[random-names]") {
    REQUIRE_FALSE(random_names().empty());
    const std::set<std::string_view> different(random_names().begin(), random_names().end());
    CHECK(different.size() == random_names().size());
    for (const std::string_view name : random_names()) {
        CAPTURE(name);
        // A name the editor takes without a problem: ASCII the game draws,
        // 16 characters at most.
        wh::game::TeamEdit edit(wh::assets::Team(), 0);
        for (std::size_t index = 0; index < wh::game::TEAM_NAME_COUNT; ++index) {
            edit.type_name(index, name);
        }

        CHECK(edit.problem().empty());
        CHECK(name.size() <= wh::game::MOST_NAME_CHARACTERS);
        CHECK(std::ranges::all_of(name, [](char letter) { return letter >= ' ' && letter <= '~'; }));
        CHECK(wh::assets::team_text(edit.team().worm_names.at(0)) == name);
    }
}

TEST_CASE("a draw picks a random name, every draw one, going round the list", "[random-names]") {
    const auto count = static_cast<std::uint32_t>(random_names().size());
    CHECK(random_name(0) == random_names().front());
    CHECK(random_name(count - 1) == random_names().back());
    CHECK(random_name(count) == random_names().front());
    CHECK(random_name(0xFFFF'FFFFU) == random_names()[0xFFFF'FFFFU % count]);
}
