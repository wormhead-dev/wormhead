// SPDX-License-Identifier: GPL-3.0-or-later
// construct_objects (setup/match_objects.hh): S3 to S4 of the match setup.
// On every recording with the setup's captures (the 20 parity matches,
// placed on spawn keys, and the 8 replays, most placed by hand) WA.exe's
// state at S3 goes in and its state at S4 must come out: both stream
// records byte for byte, the same tree, the same state outside the stream,
// the spawn keys and the placement generator. The cases that change S3
// start from the S3 of a match the test sets up.
#include <match/registry.hh>

#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/finalize.hh>
#include <wh/sim/setup/match_objects.hh>
#include <wh/sim/setup/match_world.hh>
#include <wh/sim/state/match_setup.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/setup_checkpoint.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::file_bytes;
using wh::sim::testing::match_before_tree;
using wh::sim::testing::pointer_file;
using wh::sim::testing::recordings_in;

namespace {

std::vector<std::filesystem::path> setup_recordings() {
    auto files = recordings_in(wh::testing::recordings());

    for (auto& path : recordings_in(wh::testing::recordings() / "setup")) {
        files.push_back(std::move(path));
    }

    return files;
}

std::optional<recording::Recording> recording_at(const std::filesystem::path& path) {
    const std::vector<std::uint8_t> bytes = file_bytes(path);
    if (pointer_file(bytes)) {
        return std::nullopt;
    }

    return recording::decode(bytes);
}

setup::BuiltMatch before_tree(const recording::Recording& match) {
    auto built = match_before_tree(match);
    REQUIRE(built.has_value());
    return std::move(built).value();
}

void check_against_s4(const recording::Recording& match, const setup::BuiltMatch& built) {
    const recording::Snapshot& wanted = match.initial;
    StateLayout layout;
    const StateImage image = write_state(built.state, &layout);
    INFO(wh::sim::testing::first_difference(image, wanted.image, layout));
    CHECK(image == wanted.image);
    const auto theirs = recording::starting_state(match);
    REQUIRE(theirs.has_value());
    CHECK(wh::sim::testing::tree_shape(built.state) == wh::sim::testing::tree_shape(theirs.value()));
    TransientImage wanted_transient = transient_of(theirs.value());
    // Recordings made before the recorder read the players' presence carry
    // none of it; theirs is then the start's, which no step has changed.
    const bool names_presence =
        std::ranges::any_of(wanted.values, [](const NamedValue& value) { return value.first == "host"; });
    if (!names_presence) {
        wanted_transient.fields.presence = built.state.transient.presence;
    }

    // Nor did they read the cursor before it was named.
    const bool names_cursor =
        std::ranges::any_of(wanted.values, [](const NamedValue& value) { return value.first == "cursor x"; });
    if (!names_cursor) {
        wanted_transient.fields.cursor = built.state.transient.cursor;
    }

    CHECK(transient_of(built.state) == wanted_transient);
    CHECK(built.state.transient.placement_random == theirs.value().transient.placement_random);
    CHECK(built.state.spawn_keys == wanted.spawn_keys);
    CHECK(built.state.landscape == wanted.landscape);
    CHECK(built.state.setup == theirs.value().setup);
    CHECK(std::ranges::equal(bytes_of(built.settings), match.scheme));
    CHECK(built.state.unported.parts.empty());
}

}  // namespace

TEST_CASE("the tree built from WA.exe's state at S3 is WA.exe's at S4 on every recording", "[dataset][setup]") {
    std::size_t checked = 0;

    for (const auto& path : setup_recordings()) {
        INFO(path.filename().string());
        const auto match = recording_at(path);
        if (!match) {
            continue;  // a pointer file, not a recording
        }

        auto built = before_tree(*match);
        const auto result = setup::construct_objects(built);
        REQUIRE(result.has_value());
        check_against_s4(*match, built);
        ++checked;
    }

    CHECK(checked >= 20);
}

// The whole construction from S1: the world (init_match_world), the match
// data with the weapon table (finalize_match_data) and the tree, against
// WA.exe's S4.
TEST_CASE("the construction from WA.exe's S1 gives WA.exe's S4 on every recording", "[dataset][setup]") {
    std::size_t checked = 0;

    for (const auto& path : setup_recordings()) {
        INFO(path.filename().string());
        const auto match = recording_at(path);
        if (!match) {
            continue;  // a pointer file, not a recording
        }

        REQUIRE(match->launch_settings.size() == sizeof(SettingsBlock));
        REQUIRE(match->land.has_value());
        const auto launch = std::make_unique<SettingsBlock>(
            settings_block_of(std::span(match->launch_settings).first<sizeof(SettingsBlock)>()));
        setup::GameData data;
        data.glyphs = match->glyphs;
        data.shapes = match->shapes;
        data.shapes[LANDSCAPE_SHAPE].reset();
        data.landscape_cuts = match->landscape_cuts;
        data.target_images = match->target_images;
        data.arrow_images = match->arrow_images;
        auto world = setup::init_match_world(*launch, match->land.value(), data, match->host);
        REQUIRE(world.has_value());
        setup::BuiltMatch& built = world.value();
        setup::finalize_match_data(built);

        // The weapons' names are WA.exe's string addresses, which wh-sim
        // leaves 0.
        for (std::size_t kind = 0; kind < WEAPON_COUNT; ++kind) {
            built.state.setup.weapons[kind].name = match->weapons[kind].name;
            built.state.setup.weapons[kind].short_name = match->weapons[kind].short_name;
        }

        REQUIRE(setup::construct_objects(built).has_value());
        check_against_s4(*match, built);
        ++checked;
    }

    CHECK(checked >= 20);
}

TEST_CASE("the construction refuses logic version -2 and the older stream layouts", "[setup]") {
    setup::BuiltMatch legacy = wh::testing::synthetic_before_tree({});
    legacy.settings.logic_version = -2;
    const auto refused_legacy = setup::construct_objects(legacy);
    REQUIRE_FALSE(refused_legacy.has_value());
    CHECK(refused_legacy.error().blocker == setup::SetupBlocker::LEGACY_MANAGER);
    CHECK(legacy.state.objects.size() == 0);

    setup::BuiltMatch old = wh::testing::synthetic_before_tree({});
    // -2 is the legacy manager's; the older layouts are below it.
    old.settings.logic_version = FIRST_STREAM_VERSION - 2;
    const auto refused_old = setup::construct_objects(old);
    REQUIRE_FALSE(refused_old.has_value());
    CHECK(refused_old.error().blocker == setup::SetupBlocker::STREAM_LAYOUT);
}

TEST_CASE("the scheme's mines go under the projectiles' listener before the teams", "[setup]") {
    setup::BuiltMatch mined = wh::testing::synthetic_before_tree({});
    mined.settings.placed_objects = 4;
    mined.settings.placed_object_kind = PlacedObjects::MINES;
    mined.settings.placed_mine_fuse = 3;
    mined.state.settings.max_mines = 8;
    REQUIRE(setup::construct_objects(mined).has_value());
    std::vector<ObjectId> mines;

    for (const auto& node : mined.state.objects) {
        if (std::holds_alternative<Mine>(node.kind)) {
            mines.push_back(node.id);
        }
    }

    REQUIRE(mines.size() == 4);
    // Before the worms in the world's order.
    CHECK(mined.state.world.entities.index_of(mines.front()) <
          mined.state.world.entities.index_of(find_worm(mined.state.objects, 1, 1)));
}

TEST_CASE("a scheme that tracks objects starts with an empty table", "[setup]") {
    setup::BuiltMatch built = wh::testing::synthetic_before_tree({});
    built.state.settings.tracked_objects = true;
    REQUIRE(setup::construct_objects(built).has_value());
    REQUIRE(built.state.tracked.has_value());
    CHECK(built.state.tracked.value()[0].value == 0u);
    CHECK(built.state.frame_time_scale == built.settings.frame_time_scale);
}

TEST_CASE("the construction of the objects leaves the match's setup as it found it", "[setup]") {
    setup::BuiltMatch built = wh::testing::synthetic_before_tree({});
    const auto before = std::make_unique<MatchSetup>(built.state.setup);
    REQUIRE(setup::construct_objects(built).has_value());
    CHECK(built.state.setup == *before);
}

TEST_CASE("a map without a border gets its decor, one with a border none", "[setup]") {
    for (const bool border : {false, true}) {
        CAPTURE(border);
        setup::BuiltMatch built = wh::testing::synthetic_before_tree({});
        built.state.setup.has_border = border;
        REQUIRE(setup::construct_objects(built).has_value());
        const auto decor = std::ranges::count_if(
            built.state.objects, [](const auto& node) { return std::holds_alternative<Decor>(node.kind); });
        CHECK((decor > 0) == !border);
    }
}
