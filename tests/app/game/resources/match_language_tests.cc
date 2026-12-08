// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_language.hh>

#include <wh/assets/text/language.hh>
#include <wh/assets/text/language_ids.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/weapon.hh>
#include <wh/sim/messages/status_line.hh>

#include <support/captured_logs.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using wh::assets::BASE_LANGUAGE;
using wh::filesystem::GameFolder;
using wh::game::MatchLanguage;
using wh::testing::TempFolder;

constexpr std::string_view ENGLISH = "DATA\\User\\Languages\\3.8.1\\English.txt";
constexpr std::string_view FRENCH = "DATA\\User\\Languages\\3.8.1\\French.txt";
constexpr std::size_t BAZOOKA = 1;
constexpr std::size_t GRENADE = 6;
constexpr std::int32_t LOGIC_VERSION = 500;

// A language file with a few of the match's words; the grenade has no long
// name.
constexpr std::string_view FILE_TEXT =
    "\xEF\xBB\xBF"
    "English\n"
    "GAME_BAZOOKA \"Bazooka\"\n"
    "GAME_LONG_BAZOOKA \"Bazooka Long\"\n"
    "GAME_GRENADE \"Grenade\"\n"
    "GAME_SEC \"sec\"\n"
    "GAME_UTIL \"Util\"\n"
    "GAME_SHOTS \"\\1 shots\"\n";

// Another language, which words only the bazooka.
constexpr std::string_view FRENCH_TEXT =
    "\xEF\xBB\xBF"
    "French\n"
    "GAME_BAZOOKA \"Bazooka FR\"\n";

void write(const GameFolder& folder, std::string_view path, std::string_view text) {
    std::vector<std::uint8_t> bytes;
    for (const char character : text) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    REQUIRE(folder.write(path, bytes));
}

void write_english(const GameFolder& folder) { write(folder, ENGLISH, FILE_TEXT); }

}  // namespace

TEST_CASE("a match's words come from the game's English file", "[game]") {
    const TempFolder temp("wh-app-game-words");
    const GameFolder folder(temp.root());
    write_english(folder);

    MatchLanguage words(folder, BASE_LANGUAGE, LOGIC_VERSION);
    const std::span<const std::string_view> names = words.weapon_names();
    REQUIRE(names.size() == wh::ids::WEAPON_COUNT);
    CHECK(names[BAZOOKA] == "Bazooka");
    CHECK(names[GRENADE] == "Grenade");
    CHECK(words.ready_label() == "sec");
    CHECK(words.util_label() == "Util");

    // The board's lines are worded from the same file, a weapon by its long
    // name.
    const auto shots = static_cast<std::int32_t>(wh::assets::LanguageString::GAME_SHOTS);
    CHECK(words.text({.kind = wh::sim::LineTextKind::STRING, .id = shots, .number = 3}) == "3 shots");
    CHECK(words.text({.kind = wh::sim::LineTextKind::WEAPON_STATUS, .id = static_cast<std::int32_t>(BAZOOKA)}) ==
          "Bazooka Long");
}

TEST_CASE("a word the file lacks, or every word without the file, is its key", "[game]") {
    const TempFolder temp("wh-app-game-words");
    const GameFolder folder(temp.root());

    const MatchLanguage none(folder, BASE_LANGUAGE, LOGIC_VERSION);
    CHECK(none.weapon_names()[BAZOOKA] == "GAME_BAZOOKA");
    CHECK(none.ready_label() == "GAME_SEC");
    CHECK(none.util_label() == "GAME_UTIL");

    write_english(folder);
    MatchLanguage some(folder, BASE_LANGUAGE, LOGIC_VERSION);
    CHECK(some.weapon_names()[0] == "ERROR_L");
    CHECK(some.text({.kind = wh::sim::LineTextKind::WEAPON_STATUS, .id = static_cast<std::int32_t>(GRENADE)}) ==
          "GAME_LONG_GRENADE");
}

TEST_CASE("an English file that doesn't read is warned of, and every word is its key", "[game]") {
    const TempFolder temp("wh-app-game-words");
    const GameFolder folder(temp.root());
    // No byte order mark.
    REQUIRE(folder.write(ENGLISH, std::vector<std::uint8_t>{'E', 'n', 'g', 'l', 'i', 's', 'h', '\n'}));

    const wh::testing::CapturedLogs logs;
    const MatchLanguage words(folder, BASE_LANGUAGE, LOGIC_VERSION);
    CHECK(words.weapon_names()[BAZOOKA] == "GAME_BAZOOKA");
    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings.front().text.starts_with(
        "DATA\\User\\Languages\\3.8.1\\English.txt doesn't read, so the match shows its words' keys: "));
}

TEST_CASE("a match's words come from the language asked for, and from English where it lacks one", "[game]") {
    const TempFolder temp("wh-app-game-words");
    const GameFolder folder(temp.root());
    write_english(folder);
    write(folder, FRENCH, FRENCH_TEXT);

    MatchLanguage french(folder, "French", LOGIC_VERSION);
    CHECK(french.weapon_names()[BAZOOKA] == "Bazooka FR");
    CHECK(french.weapon_names()[GRENADE] == "Grenade");
    CHECK(french.ready_label() == "sec");
    const auto shots = static_cast<std::int32_t>(wh::assets::LanguageString::GAME_SHOTS);
    CHECK(french.text({.kind = wh::sim::LineTextKind::STRING, .id = shots, .number = 2}) == "2 shots");
}

TEST_CASE("a language that's missing or doesn't read is warned of, and English is shown", "[game]") {
    const TempFolder temp("wh-app-game-words");
    const GameFolder folder(temp.root());
    write_english(folder);

    const wh::testing::CapturedLogs logs;
    const MatchLanguage missing(folder, "French", LOGIC_VERSION);
    CHECK(missing.weapon_names()[BAZOOKA] == "Bazooka");

    write(folder, FRENCH, "French\n");
    const MatchLanguage unread(folder, "French", LOGIC_VERSION);
    CHECK(unread.weapon_names()[BAZOOKA] == "Bazooka");

    const auto warnings = logs.warnings();
    REQUIRE(warnings.size() == 2);
    CHECK(warnings[0].text == "DATA\\User\\Languages\\3.8.1\\French.txt is missing, so the match shows English words");
    CHECK(warnings[1].text.starts_with(
        "DATA\\User\\Languages\\3.8.1\\French.txt doesn't read, so the match shows English words: "));
}
