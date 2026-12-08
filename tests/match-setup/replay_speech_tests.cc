// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::speech_places: each team's bank from the data root or the game
// folder by its record's flag, the default bank when the folder is missing,
// and the common bank.
#include <wh/match_setup/replay_speech.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wagame = wh::protocol::wagame;

namespace {

wagame::TeamSlot team(std::string_view bank, bool built_in) {
    wagame::TeamSlot slot{};

    for (const char letter : bank) {
        slot.speech_bank.bytes.push_back(static_cast<std::uint8_t>(letter));
    }

    slot.speech_from_data_root = built_in ? 1 : 0;
    return slot;
}

// A game folder holding these folders.
wh::match_setup::FolderExists folders(std::set<std::string, std::less<>> paths) {
    return [held = std::move(paths)](std::string_view relative) { return held.contains(relative); };
}

}  // namespace

TEST_CASE("a team's speech bank is the data root's or the game folder's by its record", "[speech places]") {
    wagame::Header header;
    header.teams[0] = team("Scottish", true);
    header.teams[2] = team("Mine", false);
    const auto places =
        wh::match_setup::speech_places(header, folders({R"(Data\user\speech\Scottish)", R"(user\speech\Mine)"}));
    REQUIRE(places.teams.size() == 2);
    CHECK(places.teams[0].base == R"(Data\user\speech)");
    CHECK(places.teams[0].bank == "Scottish");
    CHECK(places.teams[1].base == R"(user\speech)");
    CHECK(places.teams[1].bank == "Mine");
    CHECK(places.common.base == R"(Data\user\speech)");
    CHECK(places.common.bank == "English");
}

TEST_CASE("a team whose bank's folder is missing speaks the default bank", "[speech places]") {
    wagame::Header header;
    header.teams[0] = team("Gone", false);
    header.teams[1] = team("Gone", true);
    const auto places = wh::match_setup::speech_places(header, folders({R"(user\speech\Gone)"}), "Russian");
    REQUIRE(places.teams.size() == 2);
    CHECK(places.teams[0].bank == "Gone");
    CHECK(places.teams[1].base == R"(Data\user\speech)");
    CHECK(places.teams[1].bank == "Russian");
    CHECK(places.common.bank == "Russian");
}

TEST_CASE("a bank's name ends at its first 0", "[speech places]") {
    wagame::Header header;
    wagame::TeamSlot slot = team("Cyborg", true);
    slot.speech_bank.bytes.push_back(0);
    slot.speech_bank.bytes.push_back(static_cast<std::uint8_t>('x'));
    header.teams[0] = slot;
    const auto places = wh::match_setup::speech_places(header, folders({R"(Data\user\speech\Cyborg)"}));
    REQUIRE(places.teams.size() == 1);
    CHECK(places.teams[0].bank == "Cyborg");
}
