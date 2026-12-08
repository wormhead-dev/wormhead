// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_samples.hh>

#include <support/temp_folder.hh>
#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

using wh::assets::make_team_path;
using wh::assets::Team;
using wh::filesystem::GameFolder;
using wh::game::fanfare_sample;
using wh::game::voice_sample;
using wh::testing::TempFolder;

namespace {

using Bytes = std::vector<std::uint8_t>;

// A WAV the front end reads, told apart by its frames: two, as a sound
// buffer holds at least 4 bytes.
Bytes wav_of(std::int16_t frame) {
    return wh::audio::test::wave(
        {.channels = 1, .rate = 22050, .bits = 16, .data = wh::audio::test::samples16({frame, frame})});
}

Team voiced(const std::string& bank, bool built_in) {
    Team team;
    team.speech_bank = make_team_path(bank);
    team.speech_bank_built_in = built_in ? 1 : 0;
    return team;
}

Team with_fanfare(const std::string& fanfare, bool built_in) {
    Team team;
    team.fanfare = make_team_path(fanfare);
    team.fanfare_built_in = built_in ? 1 : 0;
    return team;
}

}  // namespace

TEST_CASE("a voice's sample is a line of its bank, the installed data's for a built-in bank", "[team-samples]") {
    const TempFolder root("wh-team-samples");
    const GameFolder folder(root.root());
    REQUIRE(folder.write("Data\\User\\Speech\\English\\AMAZING.WAV", wav_of(1)));
    REQUIRE(folder.write("Data\\User\\Speech\\English\\BORING.WAV", wav_of(2)));
    REQUIRE(folder.write("Data\\User\\Speech\\English\\COWARD.WAV", wav_of(3)));
    REQUIRE(folder.write("User\\Speech\\English\\AMAZING.WAV", wav_of(4)));

    // The draw picks a line by its place in the folder's listing.
    CHECK(voice_sample(folder, voiced("English", true), 0) == wav_of(1));
    CHECK(voice_sample(folder, voiced("English", true), 4) == wav_of(2));
    CHECK(voice_sample(folder, voiced("English", true), 2) == wav_of(3));
    // The game folder's own bank of the same name.
    CHECK(voice_sample(folder, voiced("English", false), 7) == wav_of(4));
    // A bank not there has no lines.
    CHECK_FALSE(voice_sample(folder, voiced("Gone", true), 0));
    CHECK_FALSE(voice_sample(folder, voiced("Gone", false), 0));
}

TEST_CASE("a voice's sample leaves out the bank's empty files and its files that aren't WAVs", "[team-samples]") {
    const TempFolder root("wh-team-samples");
    const GameFolder folder(root.root());
    // Empty, so not a line.
    REQUIRE(folder.write("User\\Speech\\Mine\\ALPHA.WAV", Bytes{}));
    REQUIRE(folder.write("User\\Speech\\Mine\\BRAVO.wav", wav_of(5)));
    // Not a .wav, nor a folder.
    REQUIRE(folder.write("User\\Speech\\Mine\\CHARLIE.txt", wav_of(6)));
    REQUIRE(folder.write("User\\Speech\\Mine\\DELTA.WAV\\inside.wav", wav_of(7)));

    // One line: every draw takes it.
    CHECK(voice_sample(folder, voiced("Mine", false), 0) == wav_of(5));
    CHECK(voice_sample(folder, voiced("Mine", false), 0xFFFF'FFFFU) == wav_of(5));

    // A line the front end can't read is drawn, and gives no sample.
    REQUIRE(folder.write("User\\Speech\\Broken\\ONLY.WAV", Bytes{'n', 'o', 't', ' ', 'a', ' ', 'w', 'a', 'v'}));
    CHECK_FALSE(voice_sample(folder, voiced("Broken", false), 0));
}

TEST_CASE("a voice's sample is drawn from the bank's first 57 lines", "[team-samples]") {
    const TempFolder root("wh-team-samples");
    const GameFolder folder(root.root());
    constexpr std::size_t LINES = 60;
    for (std::size_t line = 0; line < LINES; ++line) {
        REQUIRE(folder.write(std::format("User\\Speech\\Many\\LINE{:02}.WAV", line),
                             wav_of(static_cast<std::int16_t>(line))));
    }

    CHECK(voice_sample(folder, voiced("Many", false), 56) == wav_of(56));
    // The draw goes round the 57 kept, never to the lines past them.
    CHECK(voice_sample(folder, voiced("Many", false), 57) == wav_of(0));
    CHECK(voice_sample(folder, voiced("Many", false), 59) == wav_of(2));
}

TEST_CASE("a fanfare's sample is its file, or else the default fanfare", "[team-samples]") {
    const TempFolder root("wh-team-samples");
    const GameFolder folder(root.root());
    REQUIRE(folder.write("Data\\User\\Fanfare\\Brazil.wav", wav_of(1)));
    REQUIRE(folder.write("User\\Fanfare\\Brazil.wav", wav_of(2)));
    REQUIRE(folder.write("User\\Fanfare\\Broken.wav", Bytes{1, 2, 3}));

    CHECK(fanfare_sample(folder, with_fanfare("Brazil", true)) == wav_of(1));
    CHECK(fanfare_sample(folder, with_fanfare("Brazil", false)) == wav_of(2));
    // Without the default fanfare in the installed data, nothing plays.
    CHECK_FALSE(fanfare_sample(folder, with_fanfare("Gone", false)));

    // The default fanfare takes the place of one gone or one that doesn't
    // read, of either folder.
    REQUIRE(folder.write("Data\\User\\Fanfare\\Simple.wav", wav_of(3)));
    CHECK(fanfare_sample(folder, with_fanfare("Gone", false)) == wav_of(3));
    CHECK(fanfare_sample(folder, with_fanfare("Gone", true)) == wav_of(3));
    CHECK(fanfare_sample(folder, with_fanfare("Broken", false)) == wav_of(3));
    // The game folder's Simple isn't the default.
    REQUIRE(folder.write("Data\\User\\Fanfare\\Simple.wav", Bytes{1, 2, 3}));
    REQUIRE(folder.write("User\\Fanfare\\Simple.wav", wav_of(4)));
    CHECK_FALSE(fanfare_sample(folder, with_fanfare("Gone", false)));
}
