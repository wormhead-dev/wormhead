// SPDX-License-Identifier: GPL-3.0-or-later
// A new team as WA.exe's Team editor starts one.
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/new_team.hh>

#include <support/paletted_bmp.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <utility>

using wh::assets::Team;
using wh::filesystem::GameFolder;
using wh::testing::TempFolder;

namespace {

constexpr std::int32_t FLAG_WIDTH = 20;
constexpr std::int32_t FLAG_HEIGHT = 17;
constexpr std::uint8_t FILL = 3;
constexpr std::uint8_t CORNER = 7;

}  // namespace

TEST_CASE("a new team has no names, the default voice and fanfare, Gravestone 1 and the UK's flag", "[new-team]") {
    const TempFolder root("wh-new-team");
    const GameFolder folder(root.root());
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> table{};
    // Each colour its own, as the game's reader folds an index into the first
    // of its colour.
    table.at(FILL) = {.red = 1, .green = 33, .blue = 105};
    table.at(CORNER) = {.red = 200, .green = 16, .blue = 46};
    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp",
                         wh::assets::test::paletted_bmp(FLAG_WIDTH, FLAG_HEIGHT, table, FILL, CORNER)));

    const Team team = wh::game::new_team(folder);
    CHECK(wh::assets::team_text(team.name).empty());
    CHECK(wh::assets::team_text(team.worm_names.at(7)).empty());
    CHECK(team.cpu_level == 0);
    CHECK(wh::assets::team_text(team.speech_bank) == "English");
    CHECK(team.speech_bank_built_in == 1);
    CHECK(wh::assets::team_text(team.fanfare) == "Simple");
    CHECK(team.fanfare_built_in == 1);
    CHECK(team.grave == 0);
    CHECK_FALSE(team.custom_grave.has_value());
    CHECK(team.team_weapon == wh::assets::TeamWeapon::FLAME_THROWER);
    CHECK(team.statistics == Team().statistics);
    CHECK(wh::assets::team_text(team.flag_file) == "United Kingdom");
    CHECK(team.flag_built_in == 1);
    CHECK(team.flag.pixels.front() == CORNER);
    CHECK(team.flag.pixels.back() == FILL);
    CHECK(team.flag.palette.at(CORNER).colour == table.at(CORNER));

    // Without the flag's picture, the team keeps a cleared one, as the game's
    // editor does when it can't read the file.
    const TempFolder empty_root("wh-new-team-empty");
    const Team flagless = wh::game::new_team(GameFolder(empty_root.root()));
    CHECK(wh::assets::team_text(flagless.flag_file) == "United Kingdom");
    CHECK(flagless.flag == Team().flag);
}
