// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup's team speech: a team's bank is its own when the bank's
// folder is in its place, matched in any case, and when it is not the default
// bank, or with players named its player's country's; a team speaks Russian
// when its bank is named so.
#include <wh/match_setup/team_speech.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
using wh::assets::SpeechBankPlace;
using wh::filesystem::GameFolder;
using wh::sim::setup::MatchRequest;
using wh::sim::setup::PlayerChoice;
using wh::sim::setup::TeamChoice;
using wh::testing::TempFolder;

namespace {

TeamChoice team(std::string_view bank, bool built_in) {
    TeamChoice choice;

    for (const char letter : bank) {
        choice.speech_bank.push_back(static_cast<std::uint8_t>(letter));
    }

    choice.speech_from_data_root = built_in;
    return choice;
}

// A game folder of the case's own in the temporary directory, removed with
// it, so cases run side by side don't share one.
class SpeechFolder {
public:
    SpeechFolder() {
        fs::create_directories(root() / "DATA" / "User" / "Speech" / "russian");
        fs::create_directories(root() / "user" / "speech" / "English");
        std::ofstream(root() / "user" / "speech" / "Russian") << "not a folder";
    }

    [[nodiscard]] const fs::path& root() const { return temp_.root(); }

private:
    TempFolder temp_{"wh-match-setup-team-speech"};
};

// Each bank's folder, from the game folder.
std::vector<std::string> paths(const std::vector<SpeechBankPlace>& places) {
    std::vector<std::string> folders;
    folders.reserve(places.size());
    for (const SpeechBankPlace& place : places) {
        folders.push_back(place.base + "\\" + place.bank);
    }

    return folders;
}

}  // namespace

TEST_CASE("with players named, a team whose bank's folder is missing speaks its player's country's bank",
          "[team speech]") {
    // Speech countries as stored, the table's index plus 2: Poland's (36),
    // the USA's (47, the table's last), one past the table (48), and one
    // before it, which WA reads as past it.
    constexpr std::uint32_t POLAND = 36 + 2;
    constexpr std::uint32_t USA = 47 + 2;
    constexpr std::uint32_t PAST_THE_TABLE = 48 + 2;
    constexpr std::uint32_t BEFORE_THE_TABLE = 1;

    const SpeechFolder temp;
    const GameFolder folder(temp.root());
    MatchRequest request;
    const auto speaking = [](std::uint32_t speech_country) {
        PlayerChoice player;
        player.speech_country = speech_country;
        return player;
    };
    request.players[0] = speaking(POLAND);
    request.players[1] = speaking(PAST_THE_TABLE);
    request.players[2] = speaking(BEFORE_THE_TABLE);
    request.players[4] = speaking(USA);
    const auto owned = [](std::string_view bank, std::int8_t player) {
        TeamChoice choice = team(bank, false);
        choice.player = player;
        return choice;
    };
    request.teams[0] = owned("Gone", 0);
    request.teams[1] = owned("English", 0);  // its own folder is there
    request.teams[2] = owned("Gone", 1);
    request.teams[3] = owned("Gone", 2);
    request.teams[4] = owned("Gone", 3);  // a player slot with no player
    request.teams[5] = owned("Gone", 4);
    const auto places = wh::match_setup::speech_places(request, folder);
    CHECK(paths(places.teams) == std::vector<std::string>{R"(Data\user\speech\Polish)", R"(user\speech\English)",
                                                          R"(Data\user\speech\English)", R"(Data\user\speech\English)",
                                                          R"(Data\user\speech\English)",
                                                          R"(Data\user\speech\American)"});
    // The bank of the lines a team's lacks is still the default one.
    CHECK(paths({places.common}) == std::vector<std::string>{R"(Data\user\speech\English)"});

    // A team with no player, or a player past the players' slots, reads as
    // country 0 too.
    request.teams[0] = owned("Gone", -1);
    request.teams[2] = owned("Gone", static_cast<std::int8_t>(request.players.size()));
    const auto unowned = wh::match_setup::speech_places(request, folder);
    REQUIRE(unowned.teams.size() == 6);
    CHECK(paths({unowned.teams[0], unowned.teams[2]}) ==
          std::vector<std::string>{R"(Data\user\speech\English)", R"(Data\user\speech\English)"});
}

TEST_CASE("a team speaks Russian when its bank is Russian and the bank's folder is there", "[team speech]") {
    const SpeechFolder temp;
    const GameFolder folder(temp.root());
    MatchRequest request;
    request.teams[0] = team("Russian", true);  // the built-in bank, its folder in another case
    request.teams[2] = team("Russian", false);  // a file, not a folder, of that name
    request.teams[3] = team("English", true);
    TeamChoice padded = team("", true);
    padded.speech_bank = {'R', 'u', 's', 's', 'i', 'a', 'n', 0, 'x'};  // up to its first 0
    request.teams[4] = padded;
    request.teams[5] = team("Rushki", true);
    // By the roster's order: slot 1 is empty.
    CHECK(wh::match_setup::russian_speech(request, folder) == std::array{true, false, false, true, false, false});
    CHECK(folder.has_folder(R"(data\user\speech\RUSSIAN)"));
    CHECK_FALSE(folder.has_folder(R"(user\speech\Russian)"));
    CHECK_FALSE(folder.has_folder(R"(user\speech\Scottish)"));
}

TEST_CASE("a team's speech is its own bank where its folder is, else the player's country's", "[team speech]") {
    const SpeechFolder temp;
    const GameFolder folder(temp.root());
    MatchRequest request;
    request.teams[1] = team("Russian", true);
    request.teams[2] = team("English", false);
    request.teams[3] = team("Russian", false);  // a file, not a folder, of that name
    request.teams[5] = team("Scottish", true);
    const auto places = wh::match_setup::speech_places(request, folder);
    // By the roster's order: slots 0 and 4 are empty.
    CHECK(paths(places.teams) == std::vector<std::string>{R"(Data\user\speech\Russian)", R"(user\speech\English)",
                                                          R"(Data\user\speech\English)",
                                                          R"(Data\user\speech\English)"});
    CHECK(paths({places.common}) == std::vector<std::string>{R"(Data\user\speech\English)"});
    CHECK(wh::match_setup::speech_places(MatchRequest{}, folder).teams.empty());
}
