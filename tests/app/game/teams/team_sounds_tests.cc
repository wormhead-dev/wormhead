// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_sounds.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <string>
#include <vector>

using wh::filesystem::GameFolder;
using wh::game::TeamSound;
using wh::testing::TempFolder;

namespace {

using Bytes = std::vector<std::uint8_t>;

// What a sound file holds doesn't change the lists.
const Bytes SOUND{'R', 'I', 'F', 'F'};

TeamSound built_in(const std::string& name) { return {.name = name, .built_in = true}; }

TeamSound own(const std::string& name) { return {.name = name, .built_in = false}; }

}  // namespace

TEST_CASE("the editor lists the installed data's speech banks, then the game folder's", "[team-sounds]") {
    const TempFolder root("wh-team-sounds");
    const GameFolder folder(root.root());
    CHECK(wh::game::speech_banks(folder).empty());

    // A bank is a folder; the files beside the banks aren't.
    REQUIRE(folder.write("Data\\User\\Speech\\English\\IDLE.WAV", SOUND));
    REQUIRE(folder.write("Data\\User\\Speech\\american\\IDLE.WAV", SOUND));
    REQUIRE(folder.write("Data\\User\\Speech\\notes.txt", SOUND));
    REQUIRE(folder.write("User\\Speech\\Mine\\IDLE.WAV", SOUND));
    // Both folders can have a bank of one name.
    REQUIRE(folder.write("User\\Speech\\English\\IDLE.WAV", SOUND));
    // A name of 32 characters is listed, one of 33 isn't.
    const std::string longest(32, 'x');
    REQUIRE(folder.write(std::format("User\\Speech\\{}\\IDLE.WAV", longest), SOUND));
    REQUIRE(folder.write(std::format("User\\Speech\\{}\\IDLE.WAV", std::string(33, 'y')), SOUND));

    CHECK(wh::game::speech_banks(folder) ==
          std::vector<TeamSound>{built_in("american"), built_in("English"), own("English"), own("Mine"), own(longest)});
}

TEST_CASE("the editor lists the installed data's fanfares, then the game folder's, less .wav", "[team-sounds]") {
    const TempFolder root("wh-team-sounds");
    const GameFolder folder(root.root());
    CHECK(wh::game::fanfares(folder).empty());

    REQUIRE(folder.write("Data\\User\\Fanfare\\Simple.wav", SOUND));
    REQUIRE(folder.write("Data\\User\\Fanfare\\Brazil.WAV", SOUND));
    // Not a fanfare: another kind of file, or one in a folder.
    REQUIRE(folder.write("Data\\User\\Fanfare\\readme.txt", SOUND));
    REQUIRE(folder.write("Data\\User\\Fanfare\\Old\\Simple.wav", SOUND));
    REQUIRE(folder.write("User\\Fanfare\\Simple.wav", SOUND));
    const std::string longest(32, 'x');
    REQUIRE(folder.write(std::format("User\\Fanfare\\{}.wav", longest), SOUND));
    REQUIRE(folder.write(std::format("User\\Fanfare\\{}.wav", std::string(33, 'y')), SOUND));

    CHECK(wh::game::fanfares(folder) ==
          std::vector<TeamSound>{built_in("Brazil"), built_in("Simple"), own("Simple"), own(longest)});
}
