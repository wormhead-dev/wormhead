// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/replay_maps.hh>

#include <wh/game/replays/replay_map.hh>

#include <support/builtin_schemes_program.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <thread>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

namespace {

using wh::app::ReplayMaps;
using wh::game::MapPicture;
using wh::match_setup::test::SyntheticGame;
using wh::testing::TempFolder;

const std::filesystem::path RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame";

// The built-ins of every SyntheticGame's WA.exe.
const wh::assets::BuiltinSchemes& builtins() {
    static const wh::assets::BuiltinSchemes SCHEMES = wh::assets::test::made_builtin_schemes();
    return SCHEMES;
}

// As many maps as ReplayMaps keeps.
constexpr std::size_t MOST_KEPT = 16;

// The game folder with its theme files, and files that aren't recordings.
struct Folder {
    Folder() { wh::testing::install_match_files(game); }

    [[nodiscard]] std::filesystem::path root() const { return game.folder().root(); }

    [[nodiscard]] std::filesystem::path broken(std::size_t number) const {
        const std::filesystem::path file = temp.root() / std::format("broken-{}.WAgame", number);
        std::ofstream(file) << "not a recording";
        return file;
    }

    SyntheticGame game;
    TempFolder temp{"wh-app-core-maps"};
};

// What follow gives once a read of the map wanted finishes.
const std::optional<MapPicture>* finished(ReplayMaps& maps) {
    constexpr int MOST_WAITS = 30'000;
    for (int wait = 0; wait < MOST_WAITS; ++wait) {
        if (const auto* map = maps.follow()) {
            return map;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    FAIL("the map wasn't read in 30 seconds");
    return nullptr;
}

}  // namespace

TEST_CASE("a map wanted is read while the frames go on, and kept", "[app]") {
    const Folder folder;
    ReplayMaps maps;
    maps.want(RECORDING, folder.root(), builtins());
    CHECK(maps.read(RECORDING) == nullptr);

    const auto* map = finished(maps);
    REQUIRE(map != nullptr);
    CHECK(*map == wh::game::read_replay_map(RECORDING, folder.root(), builtins()));
    CHECK(map->has_value());
    CHECK(maps.read(RECORDING) == map);

    // Wanted again, it is there: nothing is read.
    maps.want(RECORDING, folder.root(), builtins());
    CHECK(maps.follow() == nullptr);
}

TEST_CASE("only the map wanted last is given when its read finishes", "[app]") {
    const Folder folder;
    const std::filesystem::path broken = folder.broken(0);
    ReplayMaps maps;
    maps.want(RECORDING, folder.root(), builtins());
    maps.want(broken, folder.root(), builtins());

    // The recording's read finishes first, and is kept; then the file that
    // isn't one is read, and has no map.
    const auto* map = finished(maps);
    REQUIRE(map != nullptr);
    CHECK_FALSE(map->has_value());
    CHECK(maps.read(broken) == map);
    REQUIRE(maps.read(RECORDING) != nullptr);
    CHECK(maps.read(RECORDING)->has_value());
}

TEST_CASE("another game folder forgets the maps, and drops the read going", "[app]") {
    const Folder folder;
    const Folder other;
    const std::filesystem::path broken = folder.broken(0);
    ReplayMaps maps;
    maps.want(broken, folder.root(), builtins());
    REQUIRE(finished(maps) != nullptr);

    maps.want(RECORDING, folder.root(), builtins());
    maps.want(RECORDING, other.root(), builtins());
    CHECK(maps.read(broken) == nullptr);

    // Wanted on the other folder, it is read again once the dropped read
    // finishes.
    const auto* map = finished(maps);
    REQUIRE(map != nullptr);
    CHECK(map->has_value());
    CHECK(maps.read(broken) == nullptr);
}

TEST_CASE("with no map wanted, none is read after the one going", "[app]") {
    const Folder folder;
    const std::filesystem::path broken = folder.broken(0);
    ReplayMaps maps;
    maps.want(RECORDING, folder.root(), builtins());
    maps.want(broken, folder.root(), builtins());
    maps.want_none();

    // The recording's read finishes and is kept, though not wanted; the
    // file after it isn't read.
    constexpr int MOST_WAITS = 30'000;
    for (int wait = 0; wait < MOST_WAITS && maps.read(RECORDING) == nullptr; ++wait) {
        CHECK(maps.follow() == nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(maps.read(RECORDING) != nullptr);
    CHECK(maps.follow() == nullptr);
    CHECK(maps.read(broken) == nullptr);
}

TEST_CASE("the maps read last are kept, the oldest forgotten", "[app]") {
    const Folder folder;
    ReplayMaps maps;
    for (std::size_t number = 0; number <= MOST_KEPT; ++number) {
        maps.want(folder.broken(number), folder.root(), builtins());
        REQUIRE(finished(maps) != nullptr);
    }

    CHECK(maps.read(folder.temp.root() / "broken-0.WAgame") == nullptr);
    CHECK(maps.read(folder.temp.root() / "broken-1.WAgame") != nullptr);
    CHECK(maps.read(folder.temp.root() / std::format("broken-{}.WAgame", MOST_KEPT)) != nullptr);
}
