// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/replays_page.hh>

#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

using wh::app::MOST_REPLAYS_LISTED;
using wh::app::replay_card_values;
using wh::app::replay_chosen;
using wh::app::replay_row_id;
using wh::app::replays_values;
using wh::game::ReplayEntry;
using wh::game::ReplayFacts;
using wh::rmlui::PageField;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

TEST_CASE("the Replays page asks for the game's folder while there is none", "[app]") {
    CHECK(replays_values({}) == PageValues{{"listed", false},
                                           {"rows", PageRows{}},
                                           {"count_note", std::string("0 recordings")},
                                           {"more", false},
                                           {"more_note", std::string()},
                                           {"old_note", false},
                                           {"play_hint", false},
                                           {"no_game", true},
                                           {"empty", false},
                                           {"lit", std::string()},
                                           {"card", false},
                                           {"card_title", std::string()},
                                           {"card_when", std::string()},
                                           {"card_old", false},
                                           {"card_action", std::string()},
                                           {"card_back", std::string("none")},
                                           {"place_note", std::string()},
                                           {"row_right", std::string("none")},
                                           {"card_facts", false},
                                           {"card_teams", PageRows{}},
                                           {"card_length", std::string()},
                                           {"card_made", std::string()},
                                           {"card_map_box", false},
                                           {"card_map", false}});
}

TEST_CASE("the Replays page says when the game's folder has no recording", "[app]") {
    const PageValues values = replays_values({.has_game = true, .entries = {}});
    CHECK(values.at("no_game") == PageValue{false});
    CHECK(values.at("empty") == PageValue{true});
}

TEST_CASE("the Replays page shows a row for each recording, with the action that plays it", "[app]") {
    const std::vector<ReplayEntry> entries{
        {.file = "b.WAgame", .date = "2026-07-03 22:34", .kind = "Offline", .title = "2-UP, 3-UP"},
        {.file = "a.WAgame", .date = "", .kind = "", .title = "a"},
    };
    const PageValues values = replays_values({.has_game = true, .entries = entries});
    CHECK(values.at("rows") == PageValue{PageRows{{{"title", std::string("2-UP, 3-UP")},
                                                   {"kind", std::string("Offline")},
                                                   {"date", std::string("2026-07-03 22:34")},
                                                   {"action", std::string("replays:play:0")},
                                                   {"old", false}},
                                                  {{"title", std::string("a")},
                                                   {"kind", std::string()},
                                                   {"date", std::string()},
                                                   {"action", std::string("replays:play:1")},
                                                   {"old", false}}}});
    CHECK(values.at("listed") == PageValue{true});
    CHECK(values.at("count_note") == PageValue{std::string("2 recordings")});
    CHECK(values.at("empty") == PageValue{false});
    CHECK(values.at("more") == PageValue{false});
    CHECK(values.at("old_note") == PageValue{false});
    // No row is lit yet, so the card tells about none, and the arrows don't
    // leave it for a row.
    CHECK(values.at("lit") == PageValue{std::string()});
    CHECK(values.at("card") == PageValue{false});
    CHECK(values.at("card_back") == PageValue{std::string("none")});
    CHECK(values.at("place_note") == PageValue{std::string()});
    CHECK(values.at("row_right") == PageValue{std::string("none")});
}

TEST_CASE("the Replays page lists the newest recordings and says when the folder holds more", "[app]") {
    std::vector<ReplayEntry> entries(MOST_REPLAYS_LISTED,
                                     ReplayEntry{.file = "a.WAgame", .date = "", .kind = "", .title = "a"});
    const PageValues all = replays_values({.has_game = true, .entries = entries});
    CHECK(std::get<PageRows>(all.at("rows")).size() == MOST_REPLAYS_LISTED);
    CHECK(all.at("more") == PageValue{false});
    CHECK(all.at("more_note") == PageValue{std::string()});

    entries.resize(MOST_REPLAYS_LISTED + 5);
    const PageValues some = replays_values({.has_game = true, .entries = entries});
    const PageRows& rows = std::get<PageRows>(some.at("rows"));
    REQUIRE(rows.size() == MOST_REPLAYS_LISTED);
    CHECK(rows.back().at("action") == PageField{std::string("replays:play:299")});
    CHECK(some.at("more") == PageValue{true});
    CHECK(some.at("more_note") == PageValue{std::string("The newest 300 of 305 recordings are listed")});
    CHECK(some.at("count_note") == PageValue{std::string("305 recordings")});
    CHECK(replays_values({.has_game = true, .entries = std::span(entries).first(1)}).at("count_note") ==
          PageValue{std::string("1 recording")});
}

TEST_CASE("a row's action names the row to play, and no other action does", "[app]") {
    CHECK(replay_chosen("replays:play:0") == std::optional<std::size_t>(0U));
    CHECK(replay_chosen("replays:play:37") == std::optional<std::size_t>(37U));
    CHECK_FALSE(replay_chosen("replays:play:"));
    CHECK_FALSE(replay_chosen("replays:play:-1"));
    CHECK_FALSE(replay_chosen("replays:play:3x"));
    CHECK_FALSE(replay_chosen("replays:play:99999999999999999999999"));
    CHECK_FALSE(replay_chosen("tab:replays"));
    CHECK_FALSE(replay_chosen(""));
}

TEST_CASE("the Replays card tells about the recording of the lit row, and where the row is", "[app]") {
    const std::vector<ReplayEntry> entries{
        {.file = "c.WAgame", .date = "2026-07-04 10:00", .kind = "Online", .title = "Night Crawlers"},
        {.file = "b.WAgame", .date = "2026-07-02 16:10", .kind = "Offline", .title = "Dirt Devils"},
        {.file = "a.WAgame", .date = "", .kind = "", .title = "a"},
    };
    // A file that didn't read gives the card its name's players alone.
    CHECK(replay_card_values(entries, 1, std::nullopt) ==
          PageValues{{"card", true},
                     {"card_title", std::string("Dirt Devils")},
                     {"card_when", std::string("Offline · 2026-07-02 16:10")},
                     {"card_old", false},
                     {"play_hint", true},
                     {"card_action", std::string("replays:play:1")},
                     {"card_back", std::string("#replay-1")},
                     {"place_note", std::string("2 of 3")},
                     {"row_right", std::string("#card-play")},
                     {"card_facts", false},
                     {"card_teams", PageRows{}},
                     {"card_length", std::string()},
                     {"card_made", std::string()},
                     {"card_map_box", true},
                     {"card_map", false}});
    // One with no kind has its date alone.
    const PageValues no_kind = replay_card_values(entries, 2, std::nullopt).value();
    CHECK(no_kind.at("card_when") == PageValue{std::string()});
    CHECK(replay_row_id(41) == "replay-41");
}

TEST_CASE("the Replays card tells about no recording the page doesn't list", "[app]") {
    const std::vector<ReplayEntry> entries(MOST_REPLAYS_LISTED + 1,
                                           ReplayEntry{.file = "a.WAgame", .date = "", .kind = "", .title = "a"});
    CHECK(replay_card_values(entries, MOST_REPLAYS_LISTED - 1, std::nullopt));
    CHECK_FALSE(replay_card_values(entries, MOST_REPLAYS_LISTED, std::nullopt));
    CHECK_FALSE(replay_card_values(entries, entries.size(), std::nullopt));
}

TEST_CASE("the Replays card tells of the sides, the teams, the length and the game from the file", "[app]") {
    const std::vector<ReplayEntry> entries{
        {.file = "b.WAgame", .date = "2026-07-02 16:10", .kind = "Offline", .title = "1-UP, 2-UP, CPU 1"},
    };
    const ReplayFacts facts{.logic_version = 500,
                            .made_by_3_8_1 = true,
                            .teams = {{.name = "1-UP", .alliance = 2, .worms = 4},
                                      {.name = "CPU 1", .alliance = 0, .worms = 1},
                                      {.name = "2-UP", .alliance = 2, .worms = 4}},
                            .length_ms = 872'980U};

    const PageValues values = replay_card_values(entries, 0, facts).value();
    // The teams of one side together, the sides in the order of their first
    // team.
    CHECK(values.at("card_title") == PageValue{std::string("1-UP, 2-UP against CPU 1")});
    // More sides are counted, and a side alone is its teams.
    ReplayFacts sides = facts;
    sides.teams.push_back({.name = "3-UP", .alliance = 5, .worms = 2});
    CHECK(replay_card_values(entries, 0, sides).value().at("card_title") == PageValue{std::string("3-way match")});
    sides.teams = {{.name = "1-UP", .alliance = 1, .worms = 2}, {.name = "2-UP", .alliance = 1, .worms = 2}};
    CHECK(replay_card_values(entries, 0, sides).value().at("card_title") == PageValue{std::string("1-UP, 2-UP")});
    CHECK(values.at("card_facts") == PageValue{true});
    CHECK(values.at("card_teams") ==
          PageValue{PageRows{
              {{"name", std::string("1-UP")}, {"colour", std::string("team-2")}, {"worms", std::string("4 worms")}},
              {{"name", std::string("CPU 1")}, {"colour", std::string("team-0")}, {"worms", std::string("1 worm")}},
              {{"name", std::string("2-UP")}, {"colour", std::string("team-2")}, {"worms", std::string("4 worms")}}}});
    // Whole seconds, with the minutes not padded.
    CHECK(values.at("card_length") == PageValue{std::string("14:32")});
    CHECK(values.at("card_made") == PageValue{std::string("3.8.1")});
    CHECK(values.at("card_old") == PageValue{false});
    CHECK(values.at("row_right") == PageValue{std::string("#card-play")});
}

TEST_CASE("the Replays card's length and game are what the file tells", "[app]") {
    const std::vector<ReplayEntry> entries{{.file = "a.WAgame", .date = "", .kind = "", .title = "a"}};
    const auto with = [&entries](const ReplayFacts& facts) { return replay_card_values(entries, 0, facts).value(); };
    ReplayFacts facts{.logic_version = 500, .made_by_3_8_1 = true, .teams = {}, .length_ms = 65'000U};

    CHECK(with(facts).at("card_length") == PageValue{std::string("1:05")});
    facts.length_ms = 3'665'000U;
    CHECK(with(facts).at("card_length") == PageValue{std::string("1:01:05")});
    // A file that holds only the turns' frames doesn't tell.
    facts.length_ms.reset();
    CHECK(with(facts).at("card_length") == PageValue{std::string()});
    facts.made_by_3_8_1 = false;
    CHECK(with(facts).at("card_made") == PageValue{std::string("Another version")});
    // A match with WORMHEAD rules is one that no version of WA plays.
    facts.wormhead = true;
    CHECK(with(facts).at("card_made") == PageValue{std::string("WORMHEAD")});
    facts.made_by_3_8_1 = true;
    CHECK(with(facts).at("card_made") == PageValue{std::string("WORMHEAD")});
    // With no team the title is the file's name's.
    CHECK(with(facts).at("card_title") == PageValue{std::string("a")});
    CHECK(with(facts).at("card_teams") == PageValue{PageRows{}});
}

TEST_CASE("a recording too old to play is tagged in the list and has no button on its card", "[app]") {
    std::vector<ReplayEntry> entries{
        {.file = "b.WAgame", .date = "2026-07-02 16:10", .kind = "Offline", .title = "1-UP, 2-UP"},
        {.file = "a.WAgame", .date = "2011-03-03 22:40", .kind = "Online", .title = "Old Guard", .too_old = true},
    };
    const PageValues listed = replays_values({.has_game = true, .entries = entries});
    const PageRows& rows = std::get<PageRows>(listed.at("rows"));
    CHECK(rows[0].at("old") == PageField{false});
    CHECK(rows[1].at("old") == PageField{true});
    // Its tag takes the kind's place.
    CHECK(rows[0].at("kind") == PageField{std::string("Offline")});
    CHECK(rows[1].at("kind") == PageField{std::string()});
    CHECK(listed.at("old_note") == PageValue{true});

    // Its card says so, the file's logic version over the list's when read.
    const auto old = replay_card_values(entries, 1, std::nullopt).value();
    CHECK(old.at("card_old") == PageValue{true});
    CHECK(old.at("card_action") == PageValue{std::string()});
    CHECK(old.at("row_right") == PageValue{std::string("none")});
    // The foot doesn't offer to play it, but a row that plays it does.
    CHECK(old.at("play_hint") == PageValue{false});
    CHECK(listed.at("play_hint") == PageValue{true});
    CHECK(replay_card_values(entries, 0, std::nullopt).value().at("play_hint") == PageValue{true});
    ReplayFacts facts{.logic_version = 33, .made_by_3_8_1 = false, .teams = {}, .length_ms = std::nullopt};
    CHECK(replay_card_values(entries, 1, facts).value().at("card_old") == PageValue{false});
    facts.logic_version = 32;
    CHECK(replay_card_values(entries, 0, facts).value().at("card_old") == PageValue{true});

    // Only the listed rows count for the note.
    std::vector<ReplayEntry> many(MOST_REPLAYS_LISTED, entries[0]);
    many.push_back(entries[1]);
    CHECK(replays_values({.has_game = true, .entries = many}).at("old_note") == PageValue{false});
}
