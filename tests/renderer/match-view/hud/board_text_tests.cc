// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's board words: a list's line by its draw, a string
// with its name or number, the health gained, a weapon's status and the weapons
// a crate gave, all filled in WA's templates.
#include <wh/assets/text/language_ids.hh>
#include <wh/renderer/match_view/hud/board_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::LanguageString;
using wh::renderer::match_view::BoardLanguage;
using wh::sim::LineText;
using wh::sim::LineTextKind;

namespace {

constexpr std::string_view FILE_TEXT =
    "\xEF\xBB\xBF"
    "English\n"
    "GAME_START_COMMENTS \"\\1 starts\\,Go \\1 (\\2)\\,Third\"\n"
    "GAME_NO_SHOTS \"\"\n"
    "GAME_SHOTS \"\\1 shots\"\n"
    "GAME_NET_FAIL \"\\1 left\"\n"
    "GAME_SEC \"sec\"\n"
    "GAME_MIN_BOUNCE \"Low\"\n"
    "GAME_MAX_BOUNCE \"High\"\n"
    "GAME_HERD \"Herd\"\n";

wh::assets::LanguageTable english() {
    std::vector<std::uint8_t> bytes;

    for (const char character : FILE_TEXT) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    return wh::assets::LanguageTable(wh::assets::read_language_file(bytes).value());
}

constexpr std::array<std::string_view, 2> WEAPON_NAMES{"Nothing", "Bazooka Long"};

LineText named(LineText text, std::string_view name) {
    for (std::size_t at = 0; at < name.size(); ++at) {
        text.name.at(at) = static_cast<std::uint8_t>(name[at]);
    }

    return text;
}

std::int32_t id(LanguageString key) { return static_cast<std::int32_t>(key); }

}  // namespace

TEST_CASE("a list's line is its draw's low byte modulo its length, filled with the name and number", "[board-text]") {
    const auto table = english();
    const BoardLanguage language{.english = &table, .logic_version = 500, .weapon_names = WEAPON_NAMES};
    const LineText list{.kind = LineTextKind::LIST, .id = id(LanguageString::GAME_START_COMMENTS), .number = 5};
    CHECK(wh::renderer::match_view::board_text(named(list, "Boody"), language) == "Boody starts");
    LineText second = named(list, "Boody");
    second.draw = 1;
    CHECK(wh::renderer::match_view::board_text(second, language) == "Go Boody (5)");
    second.draw = 0x104;  // only the low byte counts: 4 % 3
    CHECK(wh::renderer::match_view::board_text(second, language) == "Go Boody (5)");
    // A list the language does not have is its key, one line long.
    const LineText missing{.kind = LineTextKind::LIST, .id = id(LanguageString::GAME_TEAM_WIN_COMMENTS), .draw = 7};
    CHECK(wh::renderer::match_view::board_text(missing, language) == "GAME_TEAM_WIN_COMMENTS");
    // An empty list, or an id past the table, has no words.
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::LIST, .id = id(LanguageString::GAME_NO_SHOTS)},
                                               language)
              .empty());
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::LIST, .id = -1}, language).empty());
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::LIST, .id = 0x7FFFFFFF}, language).empty());
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::NONE}, language).empty());
    CHECK(wh::renderer::match_view::board_text({.kind = static_cast<LineTextKind>(99)}, language).empty());
    // A name filling all twenty bytes has no terminator.
    CHECK(wh::renderer::match_view::board_text(named(list, "ABCDEFGHIJKLMNOPQRST"), language) ==
          "ABCDEFGHIJKLMNOPQRST starts");
}

TEST_CASE("a string takes its name, or else its number in its style", "[board-text]") {
    const auto table = english();
    const BoardLanguage language{.english = &table, .logic_version = 500, .weapon_names = WEAPON_NAMES};
    const LineText shots{.kind = LineTextKind::STRING, .id = id(LanguageString::GAME_SHOTS), .number = 5};
    CHECK(wh::renderer::match_view::board_text(shots, language) == "5 shots");
    LineText plural = shots;
    plural.number_style = wh::sim::NumberStyle::PLURAL;
    CHECK(wh::renderer::match_view::board_text(plural, language) == "!5 shots");
    const LineText left{.kind = LineTextKind::STRING, .id = id(LanguageString::GAME_NET_FAIL)};
    CHECK(wh::renderer::match_view::board_text(named(left, "Team A"), language) == "Team A left");
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::STRING, .id = -2}, language).empty());
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::HEALTH_GAIN, .number = 25}, language) == "+25");
}

TEST_CASE("a weapon's status names it and the settings it shows", "[board-text]") {
    const auto table = english();
    const BoardLanguage language{.english = &table, .logic_version = 500, .weapon_names = WEAPON_NAMES};
    const LineText all{.kind = LineTextKind::WEAPON_STATUS,
                       .id = 1,
                       .number = 2,
                       .shown = wh::sim::SHOWS_FUSE | wh::sim::SHOWS_BOUNCE | wh::sim::SHOWS_PARAMETER,
                       .fuse_seconds = 3,
                       .bounce = wh::sim::Bounce::HIGH,
                       .parameter = 4};
    CHECK(wh::renderer::match_view::board_text(all, language) == "Bazooka Long (2), 3 sec, High, Herd x4");
    LineText low = all;
    low.number = 0;
    low.shown = wh::sim::SHOWS_BOUNCE;
    low.bounce = wh::sim::Bounce::LOW;
    CHECK(wh::renderer::match_view::board_text(low, language) == "Bazooka Long, Low");
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::WEAPON_STATUS, .id = 9}, language).empty());
    CHECK(wh::renderer::match_view::board_text({.kind = LineTextKind::WEAPON_STATUS, .id = -1}, language).empty());
    const LineText taken{.kind = LineTextKind::WEAPONS_TAKEN, .id = 1, .number = 3, .shown = 1};
    CHECK(wh::renderer::match_view::board_text(taken, language) == "3x Bazooka Long");
    LineText alone = taken;
    alone.shown = 0;
    CHECK(wh::renderer::match_view::board_text(alone, language) == "Bazooka Long");
}
