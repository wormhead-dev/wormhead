// SPDX-License-Identifier: GPL-3.0-or-later
// The saved teams as WA.exe's team store holds them for a run: read once,
// changed in memory, and written whole.
#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/teams/team_store.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/sim/setup/team_choice.hh>

#include <support/builtin_schemes_program.hh>
#include <support/dataset_files.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using wh::assets::Team;
using wh::game::TeamStore;
using wh::testing::TempFolder;

namespace {

Team named(const std::string& name) {
    Team team;
    team.name = wh::assets::make_team_name(name);
    return team;
}

void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// A team file with two teams, a mission won and an unlock, in a game folder.
struct FolderTeams {
    FolderTeams() {
        file.missions_won = 3;
        file.unlocks.set(wh::assets::TeamUnlock::BLOOD, true);
        file.teams = {named("1-UP"), named("CPU 1")};
        file.teams[1].cpu_level = 2;
        write_file(path(), wh::assets::write_team_file(file).value());
    }

    [[nodiscard]] std::filesystem::path path() const { return folder.root() / "User" / "Teams" / "WG.WGT"; }

    [[nodiscard]] wh::assets::TeamFile read() const {
        return wh::assets::read_team_file(wh::sim::testing::file_bytes(path())).value().file;
    }

    [[nodiscard]] TeamStore store() const { return TeamStore::read(folder.root()).value(); }

    TempFolder folder{"wh-team-store"};
    wh::assets::TeamFile file;
};

// The default scheme's last round, in which the team `name` in `slot` has
// the wins it needs.
wh::game::PlayedRound won_by(const std::string& name, std::int8_t slot) {
    const wh::game::MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    wh::game::PlayedRound last;
    std::ranges::copy(scheme.bytes(), last.launched.scheme.begin());
    wh::sim::setup::TeamChoice team;
    std::vector<std::uint8_t> bytes;
    std::ranges::transform(name, std::back_inserter(bytes),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    team.name = std::move(bytes);
    team.wins = scheme.quick_option(wh::match_setup::QuickOption::WINS);
    team.store_index = slot;
    last.counted.teams.at(0) = std::move(team);
    return last;
}

}  // namespace

TEST_CASE("the store holds the file's teams in its order, in slots 0 on, and none without it", "[team-store]") {
    const TempFolder empty("wh-team-store");
    const auto none = TeamStore::read(empty.root());
    REQUIRE(none.has_value());
    CHECK(none->teams().empty());
    CHECK(none->can_save());
    CHECK_FALSE(none->found());

    const FolderTeams saved;
    const TeamStore store = saved.store();
    CHECK(std::ranges::equal(store.teams(), saved.file.teams));
    CHECK(store.slots().slot(1) == 1);
    CHECK(store.can_save());
    CHECK(store.found());

    write_file(saved.path(), std::vector<std::uint8_t>{'W', 'G'});
    CHECK(TeamStore::read(saved.folder.root()).error() == "User\\Teams\\WG.WGT can't be read: its header is cut short");
}

TEST_CASE("a saved team is saved in its place, with the file's other teams and header as they were", "[team-store]") {
    const FolderTeams saved;
    TeamStore store = saved.store();
    Team edited = saved.file.teams[1];
    edited.name = wh::assets::make_team_name("Robots");
    edited.cpu_level = 5;
    REQUIRE(store.save(1, edited));

    wh::assets::TeamFile expected = saved.file;
    expected.teams[1] = edited;
    CHECK(saved.read() == expected);
    CHECK(std::ranges::equal(store.teams(), expected.teams));
    // Nothing is left under the name it was written as first.
    CHECK_FALSE(std::filesystem::exists(saved.path().string() + ".new"));
    CHECK(store.save(2, edited).error() == "User\\Teams\\WG.WGT has no team there");
}

TEST_CASE("a change held in memory goes in the file with the next save of any team", "[team-store]") {
    const FolderTeams saved;
    TeamStore store = saved.store();
    Team held = saved.file.teams[0];
    held.grave = 0;
    held.custom_grave = wh::assets::CustomGrave{.file = {}, .picture = {}};
    held.custom_grave->picture.pixels.fill(4);
    store.hold(0, held);
    // A place past the teams holds nothing.
    store.hold(2, held);
    CHECK(store.teams().size() == 2);
    CHECK(saved.read() == saved.file);

    REQUIRE(store.save(1, named("Robots")));
    wh::assets::TeamFile expected = saved.file;
    expected.teams[0] = held;
    // The file leaves out an own grave on one of the game's graves; the store
    // keeps it.
    expected.teams[0].custom_grave.reset();
    expected.teams[1] = named("Robots");
    CHECK(saved.read() == expected);
    CHECK(store.teams()[0] == held);
}

TEST_CASE("a new team takes the lowest free slot, and a deleted one goes, the file saved at once", "[team-store]") {
    const FolderTeams saved;
    TeamStore store = saved.store();
    REQUIRE(store.remove(0));
    wh::assets::TeamFile expected = saved.file;
    expected.teams.erase(expected.teams.begin());
    CHECK(saved.read() == expected);
    CHECK(store.slots().slot(0) == 1);

    // Slot 0, freed, is before CPU 1's slot 1, so the new team goes first.
    REQUIRE(store.add(named("Robots")));
    expected.teams.insert(expected.teams.begin(), named("Robots"));
    CHECK(saved.read() == expected);
    CHECK(store.slots().slot(0) == 0);
    CHECK(store.slots().slot(1) == 1);
    CHECK(store.remove(2).error() == "User\\Teams\\WG.WGT has no team there");
}

TEST_CASE("a new team isn't saved once the store holds the 32 teams the game keeps", "[team-store]") {
    FolderTeams saved;
    saved.file.teams.resize(wh::assets::MAX_STORED_TEAMS, named("Robots"));
    write_file(saved.path(), wh::assets::write_team_file(saved.file).value());
    TeamStore store = saved.store();
    CHECK(store.add(named("More")).error() == "User\\Teams\\WG.WGT holds 32 teams, the most the game keeps");
    CHECK(saved.read() == saved.file);
}

TEST_CASE("a match's statistics go to the teams in the slots it names, after a delete too", "[team-store]") {
    FolderTeams saved;
    saved.file.teams.insert(saved.file.teams.begin(), named("Gone"));
    write_file(saved.path(), wh::assets::write_team_file(saved.file).value());
    TeamStore store = saved.store();
    // 1-UP in slot 1 at the file's first place, and CPU 1 in slot 2 at its
    // second.
    REQUIRE(store.remove(0));
    REQUIRE(store.count_match(won_by("1-UP", 1), wh::game::MatchTotals()));
    wh::assets::TeamFile expected = saved.file;
    expected.teams.erase(expected.teams.begin());
    expected.teams[0].statistics.at(std::to_underlying(wh::assets::TeamStatistic::GAMES_WON)).multiplayer = 1;
    CHECK(saved.read() == expected);
    CHECK(std::ranges::equal(store.teams(), expected.teams));
}

TEST_CASE("the store saves nothing over a file another program changed, or one the game drops bytes of",
          "[team-store]") {
    const FolderTeams saved;
    TeamStore store = saved.store();
    CHECK_FALSE(store.stale());
    wh::assets::TeamFile other = saved.file;
    other.teams.push_back(named("Theirs"));
    write_file(saved.path(), wh::assets::write_team_file(other).value());
    CHECK(store.save(0, named("Robots")).error() == "User\\Teams\\WG.WGT changed since it was read");
    CHECK(store.stale());
    CHECK(store.count_match(won_by("1-UP", 0), wh::game::MatchTotals()).error() ==
          "User\\Teams\\WG.WGT changed since it was read");
    CHECK(saved.read() == other);
    CHECK(std::ranges::equal(store.teams(), saved.file.teams));

    // Bytes after the last team, which the game drops as it saves.
    std::vector<std::uint8_t> bytes = wh::assets::write_team_file(saved.file).value();
    bytes.push_back(0);
    write_file(saved.path(), bytes);
    TeamStore trailing = saved.store();
    CHECK_FALSE(trailing.can_save());
    CHECK(std::ranges::equal(trailing.teams(), saved.file.teams));
    CHECK(trailing.save(0, named("Robots")).error() ==
          "User\\Teams\\WG.WGT holds more than the game keeps as it saves");
    CHECK_FALSE(trailing.stale());

    std::filesystem::remove(saved.path());
    CHECK(store.save(0, named("Robots")).error() == "User\\Teams\\WG.WGT changed since it was read");
    CHECK_FALSE(std::filesystem::exists(saved.path()));
}

TEST_CASE("no team is saved without the team file, which the game makes as it starts", "[team-store]") {
    const TempFolder folder("wh-team-store-none");
    TeamStore store = TeamStore::read(folder.root()).value();
    CHECK_FALSE(store.found());
    CHECK(store.add(named("Robots")).error() == "User\\Teams\\WG.WGT isn't there");
    CHECK(store.count_match(won_by("Robots", 0), wh::game::MatchTotals()).error() == "User\\Teams\\WG.WGT isn't there");
    CHECK(store.teams().empty());
    CHECK_FALSE(store.stale());
    CHECK_FALSE(std::filesystem::exists(folder.root() / "User"));
}

TEST_CASE("a team is saved in the team file of any case the game folder has", "[team-store]") {
    const FolderTeams saved;
    const std::filesystem::path lower = saved.folder.root() / "user" / "teams";
    std::filesystem::rename(saved.folder.root() / "User", saved.folder.root() / "user");
    std::filesystem::rename(saved.folder.root() / "user" / "Teams", lower);
    std::filesystem::rename(lower / "WG.WGT", lower / "wg.wgt");

    TeamStore store = TeamStore::read(saved.folder.root()).value();
    REQUIRE(store.save(0, named("2-UP")));
    CHECK(TeamStore::read(saved.folder.root()).value().teams()[0] == named("2-UP"));
    CHECK(std::filesystem::exists(lower / "wg.wgt"));
}

TEST_CASE("a team file that can't be written says why, and the store and the file stay as they were", "[team-store]") {
    const FolderTeams saved;
    TeamStore store = saved.store();
    const TeamStore before = store;
    const std::filesystem::path saving = saved.path().string() + ".new";
    std::filesystem::create_directories(saving / "in the way");
    const auto failed = store.save(0, named("2-UP"));
    REQUIRE_FALSE(failed.has_value());
#if !defined(_WIN32)
    CHECK(failed.error().starts_with("User\\Teams\\WG.WGT can't be written: "));
#endif
    CHECK(saved.read() == saved.file);
    CHECK(store == before);
    CHECK_FALSE(store.stale());
    std::filesystem::remove_all(saving);

#if !defined(_WIN32)
    // A disk that fills up.
    std::filesystem::create_symlink("/dev/full", saving);
    CHECK(store.save(0, named("2-UP")).error() == "the disk User\\Teams\\WG.WGT is on is full");
    CHECK(saved.read() == saved.file);
    CHECK_FALSE(std::filesystem::exists(saving));
#endif
}
