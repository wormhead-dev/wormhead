// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/match_setup/quick_options.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::GravePicture;
using wh::assets::Team;
using wh::assets::TeamWeapon;
using wh::game::OwnGrave;
using wh::game::TeamEdit;
using wh::match_setup::StepWay;

namespace {

Team saved_team() {
    Team team;
    team.name = wh::assets::make_team_name(
        "B\xF3"
        "br");
    for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
        team.worm_names.at(worm) = wh::assets::make_team_name(std::string(1, static_cast<char>('A' + worm)));
    }

    team.cpu_level = 0;
    team.team_weapon = TeamWeapon::SUPER_SHEEP;
    team.grave = 2;
    return team;
}

// A grave picture all of index `index`.
GravePicture picture_of(std::uint8_t index) {
    GravePicture picture{};
    picture.pixels.fill(index);
    return picture;
}

// The team's own grave `name`, of `picture`.
wh::assets::CustomGrave grave_of(std::string_view name, const GravePicture& picture) {
    return {.file = wh::assets::make_team_path(name), .picture = picture};
}

// The saved team on its own grave `name`, with the picture it keeps.
Team own_grave(std::string_view name) {
    Team team = saved_team();
    team.grave = -1;
    team.custom_grave = grave_of(name, picture_of(9));
    return team;
}

// User\Graves's bones.bmp and skull.bmp.
std::vector<OwnGrave> listed() {
    return {{.name = "bones", .picture = picture_of(1)}, {.name = "skull", .picture = picture_of(2)}};
}

}  // namespace

TEST_CASE("the Team editor starts on the team as it was read, its names in UTF-8", "[team-edit]") {
    const TeamEdit edit(saved_team(), 3);
    CHECK(edit.place() == 3);
    CHECK(edit.was() == saved_team());
    CHECK(edit.team() == saved_team());
    CHECK(edit.name(0) ==
          "B\xC3\xB3"
          "br");
    CHECK(edit.name(1) == "A");
    CHECK(edit.name(8) == "H");
    CHECK(edit.problem().empty());
}

TEST_CASE("a name typed in is the team's when the game can keep it", "[team-edit]") {
    TeamEdit edit(saved_team(), 0);
    edit.type_name(0, "Z\xC5\x81oty");
    // The game has no Polish L with a stroke: the name stays as it was, and
    // the edit says why it can't be saved.
    CHECK(edit.team().name == saved_team().name);
    CHECK(edit.name(0) == "Z\xC5\x81oty");
    CHECK(edit.problem() == "The team's name has a character the game doesn't have");

    edit.type_name(0, "Z\xC3\xA9ro");
    CHECK(wh::assets::team_text(edit.team().name) == "Z\xE9ro");
    CHECK(edit.problem().empty());

    edit.type_name(8, "");
    CHECK(edit.problem() == "Worm 8 has no name");
    edit.type_name(8, "Seventeen letters");
    CHECK(edit.problem() == "Worm 8's name is longer than 16 characters");
    edit.type_name(8, "Sixteen letters!");
    CHECK(wh::assets::team_text(edit.team().worm_names.at(7)) == "Sixteen letters!");
    CHECK(edit.problem().empty());

    // No name past the worms'.
    edit.type_name(9, "x");
    CHECK(edit.team().worm_names.at(7) == wh::assets::make_team_name("Sixteen letters!"));
}

TEST_CASE("the special weapon goes round the eight, and a team with none starts on the first", "[team-edit]") {
    TeamEdit edit(saved_team(), 0);
    edit.step_weapon(StepWay::UP);
    CHECK(edit.team().team_weapon == TeamWeapon::FLAME_THROWER);
    edit.step_weapon(StepWay::DOWN);
    CHECK(edit.team().team_weapon == TeamWeapon::SUPER_SHEEP);

    Team none = saved_team();
    none.team_weapon = static_cast<TeamWeapon>(9);
    TeamEdit from_none(none, 0);
    from_none.step_weapon(StepWay::DOWN);
    CHECK(from_none.team().team_weapon == TeamWeapon::FLAME_THROWER);
}

TEST_CASE("the grave goes round the game's six", "[team-edit]") {
    TeamEdit edit(saved_team(), 0);
    edit.step_grave(StepWay::DOWN);
    edit.step_grave(StepWay::DOWN);
    edit.step_grave(StepWay::DOWN);
    CHECK(edit.team().grave == 5);
    edit.step_grave(StepWay::UP);
    CHECK(edit.team().grave == 0);
    CHECK_FALSE(edit.team().custom_grave.has_value());
}

TEST_CASE("the grave goes round the game's six, then User\\Graves's, each its file's picture", "[team-edit]") {
    TeamEdit edit(saved_team(), 0);
    CHECK_FALSE(edit.list_own_graves(listed()));
    CHECK(edit.team() == saved_team());
    edit.step_grave(StepWay::DOWN);
    edit.step_grave(StepWay::DOWN);
    edit.step_grave(StepWay::DOWN);
    // Down from Gravestone 1 is the last of User\Graves.
    CHECK(edit.team().grave == -1);
    CHECK(edit.team().custom_grave == grave_of("skull", picture_of(2)));
    edit.step_grave(StepWay::DOWN);
    CHECK(edit.team().custom_grave == grave_of("bones", picture_of(1)));
    edit.step_grave(StepWay::DOWN);
    CHECK(edit.team().grave == 5);
    // The record held no own grave, and one of the game's leaves it so.
    CHECK_FALSE(edit.team().custom_grave.has_value());
    edit.step_grave(StepWay::UP);
    edit.step_grave(StepWay::UP);
    edit.step_grave(StepWay::UP);
    CHECK(edit.team().grave == 0);
}

TEST_CASE("a team's own grave of User\\Graves takes its file's picture, its name in the file's case", "[team-edit]") {
    TeamEdit edit(own_grave("skull"), 0);
    CHECK_FALSE(edit.list_own_graves(listed()));
    CHECK(edit.team().grave == -1);
    CHECK(edit.team().custom_grave == grave_of("skull", picture_of(2)));
    // The team as read stays, for the save to find it in the file.
    CHECK(edit.was() == own_grave("skull"));

    // It steps from where the list has it.
    edit.step_grave(StepWay::DOWN);
    CHECK(edit.team().custom_grave == grave_of("bones", picture_of(1)));
    edit.step_grave(StepWay::UP);
    edit.step_grave(StepWay::UP);
    CHECK(edit.team().grave == 0);
    // On one of the game's, the record keeps the own grave it held as the
    // editor opened, whatever was stepped through.
    CHECK(edit.team().custom_grave == own_grave("skull").custom_grave);

    // The game's list finds a name in its file's case only, so a record's
    // name in another case is lost, as a file gone is.
    TeamEdit other_case(own_grave("SKULL"), 0);
    CHECK(other_case.list_own_graves(listed()));
    CHECK(other_case.team().grave == 0);
}

TEST_CASE("a new team on one of the game's graves holds no own grave, whatever was stepped through", "[team-edit]") {
    TeamEdit edit = TeamEdit::new_team(own_grave("skull"), 2);
    CHECK_FALSE(edit.list_own_graves(listed()));
    edit.step_grave(StepWay::DOWN);
    edit.step_grave(StepWay::DOWN);
    CHECK(edit.team().grave == 5);
    CHECK_FALSE(edit.team().custom_grave.has_value());
}

TEST_CASE("a team whose own grave User\\Graves doesn't list takes Gravestone 1", "[team-edit]") {
    TeamEdit edit(own_grave("cross"), 0);
    CHECK(edit.list_own_graves(listed()));
    CHECK(edit.team().grave == 0);
    // The game zeroes the grave's name; its picture stays.
    CHECK(edit.team().custom_grave == wh::assets::CustomGrave{.file = {}, .picture = picture_of(9)});
    CHECK(edit.was() == own_grave("cross"));

    // On another grave, the team keeps it.
    TeamEdit stepped(own_grave("cross"), 0);
    stepped.step_grave(StepWay::UP);
    stepped.step_grave(StepWay::UP);
    CHECK_FALSE(stepped.list_own_graves(listed()));
    CHECK(stepped.team().grave == 1);

    // A grave below zero with no picture of its own is none of the list's.
    Team pictureless = saved_team();
    pictureless.grave = -1;
    TeamEdit nameless(pictureless, 0);
    CHECK(nameless.list_own_graves(listed()));
    CHECK(nameless.team().grave == 0);
}

TEST_CASE("before User\\Graves is listed, a team's own grave steps to the game's", "[team-edit]") {
    TeamEdit up(own_grave("skull"), 0);
    up.step_grave(StepWay::UP);
    CHECK(up.team().grave == 0);
    CHECK(up.team().custom_grave == own_grave("skull").custom_grave);

    TeamEdit down(own_grave("skull"), 0);
    down.step_grave(StepWay::DOWN);
    CHECK(down.team().grave == 5);
}

namespace {

using wh::game::TeamSound;

TeamSound built_in_sound(std::string_view name) { return {.name = std::string(name), .built_in = true}; }

TeamSound own_sound(std::string_view name) { return {.name = std::string(name), .built_in = false}; }

// The speech banks of a game folder: the installed data's two, then two of
// its own, one of the same name as an installed one.
std::vector<TeamSound> banks() {
    return {built_in_sound("American"), built_in_sound("English"), own_sound("English"), own_sound("Mine")};
}

std::vector<TeamSound> fanfares() { return {built_in_sound("Brazil"), built_in_sound("Simple"), own_sound("Tune")}; }

// The saved team with the speech bank and fanfare `bank` and `fanfare`, as
// the game folder's own, not built in.
Team team_sounding(std::string_view bank, std::string_view fanfare) {
    Team team = saved_team();
    team.speech_bank = wh::assets::make_team_path(bank);
    team.speech_bank_built_in = 0;
    team.fanfare = wh::assets::make_team_path(fanfare);
    team.fanfare_built_in = 0;
    return team;
}

}  // namespace

TEST_CASE("a saved team keeps its voice and fanfare where the lists have them", "[team-edit]") {
    TeamEdit edit(team_sounding("Mine", "Tune"), 0);
    edit.list_sounds(banks(), fanfares());
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "Mine");
    CHECK(edit.team().speech_bank_built_in == 0);
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Tune");
    CHECK(edit.team().fanfare_built_in == 0);
    CHECK(edit.team() == edit.was());
}

TEST_CASE("a team's voice the installed data has too is the installed data's", "[team-edit]") {
    // The list's first English is the installed data's.
    TeamEdit edit(team_sounding("English", "Simple"), 0);
    edit.list_sounds(banks(), {own_sound("Simple"), built_in_sound("Simple")});
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "English");
    CHECK(edit.team().speech_bank_built_in == 1);
    // Here the game folder's Simple comes first.
    CHECK(edit.team().fanfare_built_in == 0);
}

TEST_CASE("a team's voice or fanfare the lists don't have gives way to the default, else the first", "[team-edit]") {
    // Names are matched exactly, case included.
    TeamEdit edit(team_sounding("english", "Gone"), 0);
    edit.list_sounds(banks(), fanfares());
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "English");
    CHECK(edit.team().speech_bank_built_in == 1);
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Simple");
    CHECK(edit.team().fanfare_built_in == 1);

    TeamEdit no_default(team_sounding("Gone", "Gone"), 0);
    no_default.list_sounds({own_sound("Mine"), built_in_sound("Other")}, {own_sound("Tune")});
    CHECK(wh::assets::team_text(no_default.team().speech_bank) == "Mine");
    CHECK(no_default.team().speech_bank_built_in == 0);
    CHECK(wh::assets::team_text(no_default.team().fanfare) == "Tune");
}

TEST_CASE("with no voices or fanfares listed a team keeps its names, not built in", "[team-edit]") {
    Team team = team_sounding("English", "Simple");
    team.speech_bank_built_in = 1;
    team.fanfare_built_in = 1;
    TeamEdit edit(team, 0);
    edit.list_sounds({}, {});
    CHECK(edit.team().speech_bank == team.speech_bank);
    CHECK(edit.team().speech_bank_built_in == 0);
    CHECK(edit.team().fanfare == team.fanfare);
    CHECK(edit.team().fanfare_built_in == 0);

    // Stepping an empty list changes nothing.
    edit.step_speech_bank(StepWay::UP);
    edit.step_fanfare(StepWay::DOWN);
    CHECK(edit.team().speech_bank == team.speech_bank);
    CHECK(edit.team().fanfare == team.fanfare);
}

TEST_CASE("a new team starts on the default voice and fanfare, whatever its record names", "[team-edit]") {
    TeamEdit edit = TeamEdit::new_team(team_sounding("Mine", "Tune"), 0);
    edit.list_sounds(banks(), fanfares());
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "English");
    CHECK(edit.team().speech_bank_built_in == 1);
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Simple");
    CHECK(edit.team().fanfare_built_in == 1);
}

TEST_CASE("the voice and the fanfare go round their lists", "[team-edit]") {
    TeamEdit edit(team_sounding("English", "Tune"), 0);
    edit.list_sounds(banks(), fanfares());
    edit.step_speech_bank(StepWay::UP);
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "English");
    CHECK(edit.team().speech_bank_built_in == 0);
    edit.step_speech_bank(StepWay::UP);
    edit.step_speech_bank(StepWay::UP);
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "American");
    CHECK(edit.team().speech_bank_built_in == 1);
    edit.step_speech_bank(StepWay::DOWN);
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "Mine");

    edit.step_fanfare(StepWay::UP);
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Brazil");
    CHECK(edit.team().fanfare_built_in == 1);
    edit.step_fanfare(StepWay::DOWN);
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Tune");
}

TEST_CASE("a voice's name goes over the record's as the game copies it, leaving the bytes after it", "[team-edit]") {
    Team team = team_sounding("Gone", "Tune");
    // What the game's editor left after the names.
    team.speech_bank.at(5) = 'a';
    team.speech_bank.at(9) = 'b';
    team.fanfare.at(31) = 'c';
    TeamEdit edit(team, 0);
    edit.list_sounds(banks(), fanfares());
    // "English" and its 0 cover bytes 0 to 7, so byte 9 stays.
    CHECK(edit.team().speech_bank.at(7) == 0);
    CHECK(edit.team().speech_bank.at(9) == 'b');
    CHECK(edit.team().fanfare.at(31) == 'c');

    // A name of 32 bytes fills the field, with no room for its 0.
    const std::string longest(wh::game::MOST_TEAM_SOUND_NAME, 'x');
    TeamEdit filled(team, 0);
    filled.list_sounds({own_sound(longest)}, {});
    CHECK(wh::assets::team_text(filled.team().speech_bank) == longest);
}

namespace {

using wh::game::ListedFlag;

// A team whose flag is `name`, of User\Flags\Default for a location byte
// that isn't zero.
Team flagged(std::string_view name, std::uint8_t location) {
    Team team;
    team.flag_file = wh::assets::make_team_path(name);
    team.flag_built_in = location;
    team.flag.pixels.fill(7);
    return team;
}

}  // namespace

TEST_CASE("a team's flag is looked up by its exact name in its own folder", "[team-edit]") {
    const std::vector<ListedFlag> flags{{.name = "Poland", .built_in = true},
                                        {.name = "Mine", .built_in = false},
                                        {.name = "United Kingdom", .built_in = true}};
    for (const Team& team : {flagged("Poland", 1), flagged("Mine", 0)}) {
        TeamEdit edit(team, 0);
        CHECK_FALSE(edit.list_flags(flags));
        CHECK_FALSE(edit.flag_unlisted());
        CHECK(edit.team() == team);
    }

    // Another case, another folder, a location byte other than 1, or a flag
    // not listed: the team takes the default flag of the default folder, and
    // keeps its picture.
    for (const Team& team : {flagged("poland", 1), flagged("Poland", 0), flagged("Mine", 1), flagged("Poland", 0xFF),
                             flagged("Gone", 0)}) {
        TeamEdit edit(team, 0);
        CHECK(edit.list_flags(flags));
        CHECK_FALSE(edit.flag_unlisted());
        CHECK(edit.team().flag_file == wh::assets::make_team_path("United Kingdom"));
        CHECK(edit.team().flag_built_in == 1);
        CHECK(edit.team().flag == team.flag);
        CHECK(edit.was() == team);
    }
}

TEST_CASE("a team whose flag and the default flag aren't listed has no flag lit", "[team-edit]") {
    // The old name's bytes go, all of them.
    Team team = flagged("Gone", 0);
    team.flag_file.back() = 'x';
    TeamEdit edit(team, 0);
    CHECK(edit.list_flags({{.name = "Mine", .built_in = false}}));
    CHECK(edit.flag_unlisted());
    CHECK(edit.team().flag_file == wh::assets::make_team_path("United Kingdom"));
    CHECK(edit.team().flag_built_in == 1);

    // A new team, already on the default flag, doesn't change.
    TeamEdit made = TeamEdit::new_team(flagged("United Kingdom", 1), 3);
    CHECK_FALSE(made.list_flags({}));
    CHECK(made.flag_unlisted());

    // Listed again, it is lit.
    CHECK_FALSE(made.list_flags({{.name = "United Kingdom", .built_in = true}}));
    CHECK_FALSE(made.flag_unlisted());
}
