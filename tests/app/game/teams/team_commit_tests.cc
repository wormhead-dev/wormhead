// SPDX-License-Identifier: GPL-3.0-or-later
// The team WA.exe's Team editor saves, its pictures read again.
#include <wh/assets/game_files/team.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_commit.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/match_setup/quick_options.hh>

#include <support/paletted_bmp.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

using wh::assets::FlagPicture;
using wh::assets::GravePicture;
using wh::assets::Team;
using wh::filesystem::GameFolder;
using wh::game::committed_team;
using wh::game::TeamEdit;
using wh::testing::TempFolder;

namespace {

using Bytes = std::vector<std::uint8_t>;

// A picture of `width` by `height` all of colour `fill`.
Bytes picture(std::int32_t width, std::int32_t height, std::uint8_t fill) {
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> table{};
    table.at(fill) = {.red = fill, .green = 1, .blue = 2};
    return wh::assets::test::paletted_bmp(width, height, table, fill, fill);
}

Bytes flag_bmp(std::uint8_t fill) { return picture(20, 17, fill); }

Bytes grave_bmp(std::uint8_t fill) { return picture(24, 32, fill); }

FlagPicture flag_of(const Bytes& bmp) { return wh::assets::read_flag_picture(bmp).value().picture; }

GravePicture grave_of(const Bytes& bmp) { return wh::assets::read_grave_picture(bmp).value().picture; }

// A team on the flag `name` of User\Flags\Default, whose record holds the
// picture of colour 9, and on its own grave `grave`, whose record holds the
// picture of colour 8.
Team saved_team(std::string_view name, std::string_view grave) {
    Team team;
    team.flag_file = wh::assets::make_team_path(name);
    team.flag_built_in = 1;
    team.flag = flag_of(flag_bmp(9));
    team.grave = -1;
    team.custom_grave =
        wh::assets::CustomGrave{.file = wh::assets::make_team_path(grave), .picture = grave_of(grave_bmp(8))};
    return team;
}

}  // namespace

TEST_CASE("a saved team takes its flag's and own grave's pictures from their files as it saves", "[team-commit]") {
    const TempFolder root("wh-team-commit");
    const GameFolder folder(root.root());
    REQUIRE(folder.write("User\\Flags\\Default\\Poland.bmp", flag_bmp(3)));
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", grave_bmp(4)));
    TeamEdit edit(saved_team("Poland", "Skull"), 0);
    CHECK_FALSE(edit.list_flags(wh::game::flags(folder)));
    CHECK_FALSE(edit.list_own_graves({{.name = "Skull", .picture = grave_of(grave_bmp(5))}}));

    const Team saved = committed_team(folder, edit);
    CHECK(saved.flag == flag_of(flag_bmp(3)));
    CHECK(saved.flag_built_in == 1);
    // The file as it is now, not as the editor listed it.
    REQUIRE(saved.custom_grave.has_value());
    CHECK(saved.custom_grave.value().picture == grave_of(grave_bmp(4)));

    // A file that doesn't read leaves the record's picture.
    REQUIRE(folder.write("User\\Flags\\Default\\Poland.bmp", Bytes{'B', 'M'}));
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", Bytes{'B', 'M'}));
    const Team kept = committed_team(folder, edit);
    CHECK(kept.flag == flag_of(flag_bmp(9)));
    REQUIRE(kept.custom_grave.has_value());
    CHECK(kept.custom_grave.value().picture == grave_of(grave_bmp(8)));
}

TEST_CASE("a team with no listed flag saves its location byte as 0xFF, reading the default folder", "[team-commit]") {
    const TempFolder root("wh-team-commit");
    const GameFolder folder(root.root());
    // The default flag's file is there, but the editor's list didn't have
    // it: it reads all the same.
    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp", flag_bmp(6)));
    TeamEdit edit(saved_team("Gone", "Skull"), 0);
    CHECK(edit.list_flags({}));
    REQUIRE(edit.flag_unlisted());

    const Team saved = committed_team(folder, edit);
    CHECK(saved.flag_file == wh::assets::make_team_path("United Kingdom"));
    CHECK(saved.flag_built_in == 0xFF);
    CHECK(saved.flag == flag_of(flag_bmp(6)));
    // The team as edited keeps the default folder's location byte.
    CHECK(edit.team().flag_built_in == 1);
}

TEST_CASE("a new team's pictures are its files', or none", "[team-commit]") {
    const TempFolder root("wh-team-commit");
    const GameFolder folder(root.root());
    Team team = saved_team("United Kingdom", "Skull");
    TeamEdit edit = TeamEdit::new_team(team, 2);
    // Its slot is cleared first: no file, no picture.
    Team saved = committed_team(folder, edit);
    CHECK(saved.flag == FlagPicture{});
    REQUIRE(saved.custom_grave.has_value());
    CHECK(saved.custom_grave.value().picture == GravePicture{});

    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp", flag_bmp(3)));
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", grave_bmp(4)));
    saved = committed_team(folder, edit);
    CHECK(saved.flag == flag_of(flag_bmp(3)));
    REQUIRE(saved.custom_grave.has_value());
    CHECK(saved.custom_grave.value().picture == grave_of(grave_bmp(4)));
}

TEST_CASE("a team on one of the game's graves reads no grave's file", "[team-commit]") {
    const TempFolder root("wh-team-commit");
    const GameFolder folder(root.root());
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", grave_bmp(4)));
    TeamEdit edit(saved_team("Poland", "Skull"), 0);
    edit.step_grave(wh::match_setup::StepWay::UP);
    REQUIRE(edit.team().grave == 0);

    // The record's own grave stays as it was.
    const Team saved = committed_team(folder, edit);
    REQUIRE(saved.custom_grave.has_value());
    CHECK(saved.custom_grave.value().picture == grave_of(grave_bmp(8)));
}

TEST_CASE("a new team whose United Kingdom is only the game folder's lights no flag, and saves 0xFF", "[team-commit]") {
    const TempFolder root("wh-team-commit");
    const GameFolder folder(root.root());
    // Populate looks a new team's flag up by its name in the default folder
    // only, so User\Flags's own United Kingdom isn't it.
    REQUIRE(folder.write("User\\Flags\\United Kingdom.bmp", flag_bmp(3)));
    TeamEdit edit = TeamEdit::new_team(saved_team("United Kingdom", "Skull"), 2);
    CHECK_FALSE(edit.list_flags(wh::game::flags(folder)));
    REQUIRE(edit.flag_unlisted());

    // The default folder's file isn't there: the cleared slot's zeros.
    const Team saved = committed_team(folder, edit);
    CHECK(saved.flag_file == wh::assets::make_team_path("United Kingdom"));
    CHECK(saved.flag_built_in == 0xFF);
    CHECK(saved.flag == FlagPicture{});
}
