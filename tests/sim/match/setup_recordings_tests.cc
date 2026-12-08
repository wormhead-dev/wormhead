// SPDX-License-Identifier: GPL-3.0-or-later
// The match setup's recordings (docs/design/setup.md, 6.2 and 6.5): WA.exe's state at
// the setup's capture points, recorded inside WA.exe. The eight replays in setup/ carry
// S0 to S5 and no steps; the parity matches at the top of WH_RECORDINGS_DIR carry S1 to
// S5 before their steps. In every one WA.exe's start checksum equals the fingerprint
// the setup's last pass took of the same state, so nothing ran between them.
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::file_bytes;
using wh::sim::testing::pointer_file;
using wh::sim::testing::recordings_in;

namespace {

constexpr std::array REPLAY_RECORDINGS{
    std::string_view{"files-file-2645"},      std::string_view{"files-file-3309"},
    std::string_view{"league-game-237235-1"}, std::string_view{"league-game-237246-1"},
    std::string_view{"league-game-248772-1"}, std::string_view{"league-game-248776-1"},
    std::string_view{"league-game-248777-1"}, std::string_view{"league-game-248782-1"},
};

// The regions the recorder copies at S3.
constexpr std::array BEFORE_TREE_REGIONS{
    recording::regions::SETTINGS,       recording::regions::SETUP_FIELDS, recording::regions::FRAME_BLOCK,
    recording::regions::HANDLES,        recording::regions::RANDOM_BLOCK, recording::regions::TEAM_REGION,
    recording::regions::ALLIANCE_TURNS, recording::regions::LIVE_BLOCK,   recording::regions::WORLD_WIND,
    recording::regions::WORLD_SETTLE,   recording::regions::WEAPON_TABLE,
};

// S1 to S4 as every recording with the setup's captures has them.
void check_construction_captures(const recording::Recording& match) {
    CHECK(match.launch_settings.size() == SCHEME_SIZE);
    CHECK(match.scheme.size() == SCHEME_SIZE);
    REQUIRE(match.land.has_value());
    const setup::LandFacts& land = match.land.value();
    CHECK(land.width == land.collision.width);
    CHECK(land.height == land.collision.height);
    CHECK(land.collision.rows.size() == land.collision.stride * static_cast<std::size_t>(land.height));
    REQUIRE(match.before_finalize.has_value());
    const recording::Checkpoint& before_finalize = match.before_finalize.value();
    REQUIRE(before_finalize.landscape.has_value());
    CHECK(before_finalize.landscape.value().mask.width == land.width);
    CHECK(before_finalize.spawn_keys.entries.size() == land.spawn_points.size());
    REQUIRE(match.before_tree.has_value());
    const recording::Checkpoint& before_tree = match.before_tree.value();
    std::vector<std::string_view> names;
    names.reserve(before_tree.regions.size());

    for (const recording::NamedBytes& region : before_tree.regions) {
        names.emplace_back(region.name);
    }

    CHECK(std::ranges::equal(names, BEFORE_TREE_REGIONS));
    CHECK_FALSE(before_tree.values.empty());
    CHECK(before_tree.landscape.has_value());
    CHECK_FALSE(match.initial.image.hashed.empty());
}

}  // namespace

TEST_CASE("the replays recorded at frame 0 carry S0 to S5 and no steps", "[dataset]") {
    const auto files = recordings_in(wh::testing::recordings() / "setup");
    std::vector<std::string> names;
    names.reserve(files.size());

    for (const auto& path : files) {
        names.push_back(path.stem().string());
    }

    CHECK(std::ranges::equal(names, REPLAY_RECORDINGS));

    for (const auto& path : files) {
        INFO(path.filename().string());
        const std::vector<std::uint8_t> bytes = file_bytes(path);
        if (pointer_file(bytes)) {
            SKIP("the replay recordings are pointer files, not their content");
        }

        const auto match = recording::decode(bytes);
        REQUIRE(match.has_value());
        const recording::Recording& replay = match.value();
        CHECK(replay.origin.name == path.stem().string() + ".WAgame");
        CHECK(replay.origin.sha256 != std::array<std::uint8_t, 32>{});
        REQUIRE(replay.replay.has_value());
        const recording::ReplaySource& source = replay.replay.value();
        CHECK(source.container_format == 20);
        CHECK_FALSE(source.header_chunk.empty());
        CHECK_FALSE(source.map_block.empty());
        REQUIRE(replay.worker.has_value());
        const recording::WorkerCheckpoint& worker = replay.worker.value();
        CHECK(worker.settings.size() == SCHEME_SIZE);
        CHECK(worker.land_sha256 != std::array<std::uint8_t, 32>{});
        check_construction_captures(replay);
        REQUIRE(replay.start_checksum.has_value());
        CHECK(replay.start_fingerprint == replay.start_checksum);
        CHECK(replay.steps.empty());
        // Played from a recording, so the settings block says so
        // (SettingsBlock::plays_recording) and the match is drawn.
        CHECK(replay.launch_settings[0xDB08] == 1);
        CHECK(replay.host.has_display);
        // The host switches /play had at S1 are wh-sim's defaults (the rubber
        // worm emulation, default 1, comes from the registry as the game
        // starts).
        CHECK(replay.host == wh::sim::setup::HostSwitches{});
    }
}

TEST_CASE("every recorded parity match carries S1 to S5 and its sync points", "[dataset]") {
    std::size_t sync_points = 0;

    for (const auto& path : recordings_in(wh::testing::recordings())) {
        INFO(path.filename().string());
        const auto match = recording::decode(file_bytes(path));
        REQUIRE(match.has_value());
        const recording::Recording& parity = match.value();
        CHECK(parity.origin.name == path.stem().string());
        CHECK_FALSE(parity.replay.has_value());
        CHECK_FALSE(parity.worker.has_value());
        check_construction_captures(parity);
        REQUIRE(parity.start_checksum.has_value());
        CHECK(parity.start_fingerprint == parity.start_checksum);
        // A live match, not a recording's playback.
        CHECK(parity.launch_settings[0xDB08] == 0);
        CHECK_FALSE(parity.steps.empty());
        sync_points += static_cast<std::size_t>(
            std::ranges::count_if(parity.steps, [](const recording::Step& step) { return step.sync.has_value(); }));
    }

    CHECK(sync_points > 0);
}
