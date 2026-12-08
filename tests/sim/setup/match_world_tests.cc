// SPDX-License-Identifier: GPL-3.0-or-later
// The match world, S1 to S2 (docs/design/setup.md, 2.1 and 4.7): on every
// recording, wh-sim builds the world from WA.exe's S1 (the settings block
// the world's construction starts from and the land.dat it read) and must have
// WA.exe's S2, as the setup's last pass finds it: the settings
// block byte for byte, the setup's fields wh-sim reads, the landscape, the
// spawn keys and the placement generator.
#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/match_world.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;
using wh::sim::testing::file_bytes;
using wh::sim::testing::pointer_file;
using wh::sim::testing::recordings_in;

namespace {

const std::vector<std::uint8_t>* region(const recording::Checkpoint& checkpoint, std::string_view name) {
    for (const recording::NamedBytes& named : checkpoint.regions) {
        if (named.name == name) {
            return &named.bytes;
        }
    }

    return nullptr;
}

std::optional<std::int64_t> value(const recording::Checkpoint& checkpoint, std::string_view name) {
    for (const NamedValue& named : checkpoint.values) {
        if (named.first == name) {
            return named.second;
        }
    }

    return std::nullopt;
}

// The first byte where two settings blocks differ, as a message.
std::string first_difference(std::span<const std::uint8_t> ours, std::span<const std::uint8_t> theirs) {
    for (std::size_t offset = 0; offset < ours.size(); ++offset) {
        if (ours[offset] != theirs[offset]) {
            return std::format("settings {:#06x}: wh-sim {:#04x}, WA.exe {:#04x}", offset, ours[offset],
                               theirs[offset]);
        }
    }

    return "none";
}

// The game data as the recording has it at S4: the shapes without the
// landscape's own, which the world adds.
GameData game_data_of(const recording::Recording& match) {
    GameData data;
    data.glyphs = match.glyphs;
    data.shapes = match.shapes;
    data.shapes[LANDSCAPE_SHAPE].reset();
    data.landscape_cuts = match.landscape_cuts;
    data.target_images = match.target_images;
    data.arrow_images = match.arrow_images;
    return data;
}

void check_world(const recording::Recording& match) {
    REQUIRE(match.launch_settings.size() == SCHEME_SIZE);
    REQUIRE(match.land.has_value());
    REQUIRE(match.before_finalize.has_value());
    const recording::Checkpoint& expected = match.before_finalize.value();
    const auto* settings = region(expected, recording::regions::SETTINGS);
    const auto* fields = region(expected, recording::regions::SETUP_FIELDS);
    REQUIRE(settings != nullptr);
    REQUIRE(fields != nullptr);

    const auto launch = std::make_unique<SettingsBlock>(
        settings_block_of(std::span(match.launch_settings).first<sizeof(SettingsBlock)>()));
    auto built = init_match_world(*launch, match.land.value(), game_data_of(match), match.host);
    REQUIRE(built.has_value());
    const BuiltMatch& world = built.value();

    // The settings block, byte for byte.
    const auto ours = bytes_of(world.settings);
    INFO(first_difference(ours, *settings));
    CHECK(std::ranges::equal(ours, *settings));
    CHECK(world.state.settings == settings_from_scheme(*settings));

    // The setup's fields wh-sim reads; the game data as handed over, with the
    // landscape's shape as WA.exe made it; no weapons yet.
    MatchSetup setup;
    read_setup_fields(setup, *fields);
    setup.glyphs = match.glyphs;
    setup.shapes = match.shapes;
    setup.landscape_cuts = match.landscape_cuts;
    setup.target_images = match.target_images;
    setup.arrow_images = match.arrow_images;
    CHECK(world.state.setup == setup);

    REQUIRE(expected.landscape.has_value());
    CHECK(world.state.landscape == expected.landscape.value());
    CHECK(world.state.spawn_keys == expected.spawn_keys);
    CHECK(value(expected, "placement random") == world.state.transient.placement_random.state());
    // The effects' generator is not in wh-sim's state (risk 2);
    // WA.exe's is still cleared here.
    CHECK(value(expected, "effects random") == 0);
}

}  // namespace

TEST_CASE("every parity match's world at S2 is built from its S1", "[setup][dataset]") {
    const auto files = recordings_in(wh::testing::recordings());
    REQUIRE(files.size() == 27);

    for (const auto& path : files) {
        INFO(path.filename().string());
        const auto match = recording::decode(file_bytes(path));
        REQUIRE(match.has_value());
        check_world(match.value());
    }
}

TEST_CASE("every replay recorded at frame 0 has its world at S2 built from its S1", "[setup][dataset]") {
    const auto files = recordings_in(wh::testing::recordings() / "setup");
    REQUIRE(files.size() == 8);

    for (const auto& path : files) {
        INFO(path.filename().string());
        const std::vector<std::uint8_t> bytes = file_bytes(path);
        if (pointer_file(bytes)) {
            SKIP("the replay recordings are pointer files, not their content");
        }

        const auto match = recording::decode(bytes);
        REQUIRE(match.has_value());
        check_world(match.value());
    }
}

TEST_CASE("a recording played back has no local player; a live match keeps its own", "[setup]") {
    const auto launch = std::make_unique<SettingsBlock>();
    launch->logic_version = 500;
    launch->local_player = 2;
    const LandFacts land;
    auto live = init_match_world(*launch, land, GameData{}, HostSwitches{});
    REQUIRE(live.has_value());
    CHECK(live->settings.local_player == 2);
    CHECK(live->state.settings.local_player == 2);

    launch->plays_recording = 1;
    auto playback = init_match_world(*launch, land, GameData{}, HostSwitches{});
    REQUIRE(playback.has_value());
    CHECK(playback->settings.local_player == 12);
    CHECK(playback->state.settings.local_player == 12);
}

TEST_CASE("the world takes the display from the host and the border and width from the land", "[setup]") {
    const auto launch = std::make_unique<SettingsBlock>();
    LandFacts land;
    land.width = 640;
    land.height = 480;
    land.border = 1;
    land.spawn_points = {{.x = 1, .y = 2}};
    GameData data;
    data.glyphs[5] = GlyphTiming{.speed = 1, .wraps = 1, .divisor = 2};
    CollisionShape shape;
    shape.hot_x = 3;
    data.shapes[2] = shape;
    HostSwitches host;
    host.has_display = false;
    auto built = init_match_world(*launch, land, data, host);
    REQUIRE(built.has_value());
    const MatchSetup& setup = built->state.setup;
    CHECK_FALSE(setup.has_display);
    CHECK(setup.has_border);
    CHECK(setup.map_width == 640);
    CHECK(setup.glyphs == data.glyphs);
    CHECK(setup.shapes[2] == data.shapes[2]);
    REQUIRE(setup.shapes[LANDSCAPE_SHAPE].has_value());
    CHECK(setup.shapes[LANDSCAPE_SHAPE].value().landscape);
    CHECK(built->state.landscape.clip_right == 640);
    CHECK(built->state.spawn_keys.entries == std::vector<SpawnKey>{{.key = 0x10002, .weight = 1}});
}

TEST_CASE("under the pixel bug the world keeps its landscape's mask as it was built", "[setup]") {
    for (const std::uint8_t pixel_bug : {std::uint8_t{0}, std::uint8_t{1}}) {
        CAPTURE(pixel_bug);
        const auto launch = std::make_unique<SettingsBlock>();
        launch->logic_version = 500;
        launch->pixel_bug = pixel_bug;
        LandFacts land;
        land.width = 16;
        land.height = 4;
        land.collision = {.width = 16, .height = 4, .stride = 4, .rows = std::vector<std::uint8_t>(16, 0xFF)};
        const auto built = init_match_world(*launch, land, GameData{}, HostSwitches{});
        REQUIRE(built.has_value());
        const Landscape& landscape = built->state.landscape;
        CHECK(landscape.built_mask == (pixel_bug != 0 ? landscape.mask : CollisionMask{}));
    }
}

TEST_CASE("logic version -2's legacy world is refused", "[setup]") {
    const auto launch = std::make_unique<SettingsBlock>();
    launch->logic_version = -2;
    const auto built = init_match_world(*launch, LandFacts{}, GameData{}, HostSwitches{});
    REQUIRE_FALSE(built.has_value());
    CHECK(built.error().blocker == SetupBlocker::LEGACY_MANAGER);
}
