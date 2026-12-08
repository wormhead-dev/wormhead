// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_flags.hh>

#include <support/paletted_bmp.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

using wh::filesystem::GameFolder;
using wh::game::ListedFlag;
using wh::testing::TempFolder;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes picture(std::int32_t width, std::int32_t height) {
    const std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> table{};
    return wh::assets::test::paletted_bmp(width, height, table, 1, 2);
}

Bytes flag() { return picture(20, 17); }

ListedFlag built_in(const std::string& name) { return {.name = name, .built_in = true}; }

ListedFlag own(const std::string& name) { return {.name = name, .built_in = false}; }

}  // namespace

TEST_CASE("the editor lists the default flags, then the game folder's own", "[team-flags]") {
    const TempFolder root("wh-team-flags");
    const GameFolder folder(root.root());
    CHECK(wh::game::flags(folder).empty());

    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp", flag()));
    REQUIRE(folder.write("User\\Flags\\Default\\poland.BMP", flag()));
    REQUIRE(folder.write("User\\Flags\\Mine.bmp", flag()));
    // Both folders can have a flag of one name.
    REQUIRE(folder.write("User\\Flags\\Poland.bmp", flag()));
    // A name of 32 characters is listed, one of 33 isn't.
    const std::string longest(32, 'x');
    REQUIRE(folder.write(std::format("User\\Flags\\{}.bmp", longest), flag()));
    REQUIRE(folder.write(std::format("User\\Flags\\{}.bmp", std::string(33, 'y')), flag()));
    // Not listed: another kind of file, a folder, a file that isn't a flag's
    // picture, one of another size.
    REQUIRE(folder.write("User\\Flags\\notes.txt", flag()));
    REQUIRE(folder.write("User\\Flags\\Folder.bmp\\inside.bmp", flag()));
    REQUIRE(folder.write("User\\Flags\\Broken.bmp", Bytes{'B', 'M'}));
    REQUIRE(folder.write("User\\Flags\\Grave.bmp", picture(24, 32)));
    // Not even with one side right: the scan takes exactly 20 x 17.
    REQUIRE(folder.write("User\\Flags\\Taller.bmp", picture(20, 18)));
    REQUIRE(folder.write("User\\Flags\\Wider.bmp", picture(21, 17)));

    CHECK(wh::game::flags(folder) == std::vector<ListedFlag>{built_in("poland"), built_in("United Kingdom"),
                                                             own("Mine"), own("Poland"), own(longest)});
}

TEST_CASE("the editor's scan of a folder stops after a file once 150 flags of both are listed", "[team-flags]") {
    const TempFolder root("wh-team-flags");
    const GameFolder folder(root.root());
    for (std::size_t index = 0; index < 100; ++index) {
        REQUIRE(folder.write(std::format("User\\Flags\\Default\\D{:03}.bmp", index), flag()));
        REQUIRE(folder.write(std::format("User\\Flags\\O{:03}.bmp", index), flag()));
    }

    // A file that isn't a flag's picture doesn't count.
    REQUIRE(folder.write("User\\Flags\\Default\\A.bmp", Bytes{'B', 'M'}));
    auto listed = wh::game::flags(folder);
    REQUIRE(listed.size() == wh::game::MOST_FLAGS);
    CHECK(listed.front() == built_in("D000"));
    CHECK(listed.at(99) == built_in("D099"));
    CHECK(listed.at(100) == own("O000"));
    CHECK(listed.back() == own("O049"));

    // With the default folder's 150, the scan of User\\Flags still tries its
    // first file before it stops.
    for (std::size_t index = 100; index < 150; ++index) {
        REQUIRE(folder.write(std::format("User\\Flags\\Default\\D{:03}.bmp", index), flag()));
    }

    listed = wh::game::flags(folder);
    REQUIRE(listed.size() == wh::game::MOST_FLAGS + 1);
    CHECK(listed.at(149) == built_in("D149"));
    CHECK(listed.back() == own("O000"));
}

TEST_CASE("a team's flag is read from the folder its location byte names", "[team-flags]") {
    wh::assets::Team team;
    team.flag_file = wh::assets::make_team_path("Poland");
    team.flag_built_in = 1;
    CHECK(wh::game::flag_file(team) == "User\\Flags\\Default\\Poland.bmp");
    team.flag_built_in = 0xFF;
    CHECK(wh::game::flag_file(team) == "User\\Flags\\Default\\Poland.bmp");
    team.flag_built_in = 0;
    CHECK(wh::game::flag_file(team) == "User\\Flags\\Poland.bmp");
}
