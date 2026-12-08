// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_list.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using wh::game::list_replays;
using wh::game::ReplayEntry;
using wh::testing::TempFolder;

namespace {

// A game folder with `names` as files in its User\Games.
std::filesystem::path games_folder(const TempFolder& temp, const std::vector<std::string_view>& names) {
    const std::filesystem::path games = temp.root() / "User" / "Games";
    std::filesystem::create_directories(games);
    for (const std::string_view name : names) {
        std::ofstream(games / name) << "recording";
    }

    return games;
}

std::vector<std::string> titles(const std::vector<ReplayEntry>& entries) {
    std::vector<std::string> listed;
    listed.reserve(entries.size());
    for (const ReplayEntry& entry : entries) {
        listed.push_back(entry.title);
    }

    return listed;
}

}  // namespace

TEST_CASE("a recording WA named tells its date, its kind and who played", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    const auto games = games_folder(temp, {"2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame"});

    const std::vector<ReplayEntry> entries = list_replays(temp.root());
    REQUIRE(entries.size() == 1);
    CHECK(entries.front() == ReplayEntry{.file = games / "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame",
                                         .date = "2026-07-03 22:34",
                                         .kind = "Offline",
                                         .title = "2-UP, 3-UP"});
}

TEST_CASE("a recording named otherwise is listed by its whole name", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    games_folder(temp, {"best shot ever.WAgame", "2026-07-03 no time.WAgame", "2026-07-03 22.34.53.WAgame",
                        "2026-07-04 10.00.00 [Online no end.WAgame"});

    const std::vector<ReplayEntry> entries = list_replays(temp.root());
    REQUIRE(entries.size() == 4);
    // The names with WA's date first, the newest first; a kind left open is
    // a part of who played.
    CHECK(entries[0].date == "2026-07-04 10:00");
    CHECK(entries[0].kind.empty());
    CHECK(entries[0].title == "[Online no end");
    CHECK(entries[1].date == "2026-07-03 22:34");
    CHECK(entries[1].title.empty());
    CHECK(entries[2].date.empty());
    CHECK(entries[2].title == "2026-07-03 no time");
    CHECK(entries[3].title == "best shot ever");
}

TEST_CASE("the names WA didn't write are listed whatever their case", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    games_folder(temp, {"Zebra.WAgame", "apple.WAgame", "Mango.WAgame", "2026-07-03 22.34.53 [Offline] WA's.WAgame"});

    CHECK(titles(list_replays(temp.root())) == std::vector<std::string>{"WA's", "apple", "Mango", "Zebra"});
}

TEST_CASE("the recordings are listed newest first, and only the recordings", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    const auto games =
        games_folder(temp, {"2025-01-01 10.00.00 [Offline] old.WAgame", "2026-07-03 22.34.53 [Offline] new.wagame",
                            "2026-07-03 09.00.00 [Online] morning.WAGAME", "notes.txt", "WAgame"});
    std::filesystem::create_directories(games / "folder.WAgame");

    CHECK(titles(list_replays(temp.root())) == std::vector<std::string>{"new", "morning", "old"});
}

TEST_CASE("the game's folder is found whatever the case of its folders' names", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    std::filesystem::create_directories(temp.root() / "user" / "games");
    std::ofstream(temp.root() / "user" / "games" / "one.WAgame") << "recording";

    CHECK(titles(list_replays(temp.root())) == std::vector<std::string>{"one"});
}

TEST_CASE("no folder, or one without recordings, lists none", "[game]") {
    const TempFolder temp("wh-app-game-replays");
    CHECK(list_replays({}).empty());
    CHECK(list_replays(temp.root()).empty());
    CHECK(list_replays(temp.root() / "missing").empty());

    games_folder(temp, {});
    CHECK(list_replays(temp.root()).empty());
}
