// SPDX-License-Identifier: GPL-3.0-or-later
// The setup's last pass up to the object tree (setup/finalize.hh). On every
// recording WA.exe made of a match setup, wh-sim takes WA.exe's state as
// the setup's last pass is entered (S2) and must give WA.exe's state as the
// object tree is about to be built (S3): the settings block, every region of
// the match data the stream carries, the world's blocks, the setup's fields
// wh-sim models, the transient values, the landscape and the spawn keys.
// The weapon table's names (the game keeps them elsewhere) are left
// out of the comparison.
#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/finalize.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/transient_image.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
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
using Bytes = std::vector<std::uint8_t>;

namespace {

const recording::NamedBytes* region_named(const recording::Checkpoint& checkpoint, std::string_view name) {
    const auto found = std::ranges::find(checkpoint.regions, name, &recording::NamedBytes::name);
    return found == checkpoint.regions.end() ? nullptr : &*found;
}

template <typename T>
Bytes bytes_of_value(const T& value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
    return {bytes.begin(), bytes.end()};
}

// The first byte where two regions differ, counted from the region's start,
// or nothing.
std::optional<std::string> difference(std::string_view name, const Bytes& ours, const Bytes& theirs) {
    if (ours.size() != theirs.size()) {
        return std::format("{}: {} bytes, WA.exe's {}", name, ours.size(), theirs.size());
    }

    const auto [mine, wa] = std::ranges::mismatch(ours, theirs);

    if (mine == ours.end()) {
        return std::nullopt;
    }

    const auto at = static_cast<std::size_t>(mine - ours.begin());
    return std::format("{}: +{:#x} is {:#04x}, WA.exe's {:#04x}", name, at, *mine, *wa);
}

// WA.exe's state at S2 as init_match_world will give it: the settings block,
// the setup's fields, the game data, the landscape, the spawn keys and the
// placement generator; the match data's regions start zeroed, as the match's
// construction clears them.
std::optional<BuiltMatch> at_finalize(const recording::Recording& match) {
    if (!match.before_finalize) {
        return std::nullopt;
    }

    const recording::Checkpoint& before = *match.before_finalize;
    const auto* settings = region_named(before, recording::regions::SETTINGS);
    const auto* fields = region_named(before, recording::regions::SETUP_FIELDS);
    if (settings == nullptr || fields == nullptr || settings->bytes.size() != sizeof(SettingsBlock) ||
        !before.landscape) {
        return std::nullopt;
    }

    BuiltMatch built;
    built.settings = settings_block_of(std::span(settings->bytes).first<sizeof(SettingsBlock)>());
    built.state.settings = settings_of(built.settings);
    read_setup_fields(built.state.setup, fields->bytes);
    built.state.setup.glyphs = match.glyphs;
    built.state.setup.shapes = match.shapes;
    built.state.landscape = *before.landscape;
    built.state.spawn_keys = before.spawn_keys;

    for (const auto& [name, value] : before.values) {
        if (name == "placement random") {
            built.state.transient.placement_random = wh::math::Lcg(static_cast<std::uint32_t>(value));
        }
    }

    return built;
}

// Every way the finalized match differs from WA.exe's at S3.
std::vector<std::string> differences_at_tree(const BuiltMatch& built, const recording::Recording& match) {
    std::vector<std::string> found;
    const recording::Checkpoint& tree = match.before_tree.value();
    const auto compare = [&](std::string_view name, const Bytes& ours) {
        const auto* region = region_named(tree, name);
        if (region == nullptr) {
            found.push_back(std::format("{}: not recorded", name));
        } else if (auto different = difference(name, ours, region->bytes)) {
            found.push_back(*different);
        }
    };
    const auto settings = bytes_of(built.settings);
    compare(recording::regions::SETTINGS, Bytes(settings.begin(), settings.end()));
    const MatchData& data = built.state.data;
    compare(recording::regions::FRAME_BLOCK, bytes_of_value(data.frame));
    compare(recording::regions::HANDLES, bytes_of_value(data.handles));
    compare(recording::regions::RANDOM_BLOCK, bytes_of_value(data.random));
    compare(recording::regions::TEAM_REGION, bytes_of_value(data.teams));
    compare(recording::regions::ALLIANCE_TURNS, bytes_of_value(data.alliance_turns));
    compare(recording::regions::WORLD_WIND, bytes_of_value(built.state.world.water));
    compare(recording::regions::WORLD_SETTLE, bytes_of_value(built.state.world.settling));

    // The names are WA.exe's string addresses; wh-sim keeps them 0.
    if (const auto* table = region_named(tree, recording::regions::WEAPON_TABLE)) {
        Bytes theirs = table->bytes;
        for (std::size_t kind = 0; kind < WEAPON_COUNT && theirs.size() == sizeof(WeaponDef) * WEAPON_COUNT; ++kind) {
            std::fill_n(theirs.begin() + static_cast<std::ptrdiff_t>(kind * sizeof(WeaponDef)), 8, std::uint8_t{0});
        }

        if (auto different =
                difference(recording::regions::WEAPON_TABLE, bytes_of_value(built.state.setup.weapons), theirs)) {
            found.push_back(*different);
        }
    } else {
        found.emplace_back("weapon table: not recorded");
    }

    // The setup's fields wh-sim models, as read_setup_fields reads them.
    if (const auto* fields = region_named(tree, recording::regions::SETUP_FIELDS)) {
        MatchSetup expected = built.state.setup;
        read_setup_fields(expected, fields->bytes);

        if (!(expected == built.state.setup)) {
            found.emplace_back("setup fields: a modelled field differs");
        }
    }

    // The transient values WA.exe recorded (the effects' generator is not
    // modelled).
    std::map<std::string, std::int64_t, std::less<>> ours;

    for (const auto& [name, value] : describe(transient_of(built.state))) {
        ours.emplace(name, value);
    }

    for (const auto& [name, value] : tree.values) {
        if (name == "effects random") {
            continue;
        }

        const auto mine = ours.find(name);
        if (mine == ours.end()) {
            found.push_back(std::format("value {}: not modelled", name));
        } else if (mine->second != value) {
            found.push_back(std::format("value {}: {}, WA.exe's {}", name, mine->second, value));
        }
    }

    if (!tree.landscape || !(built.state.landscape == *tree.landscape)) {
        found.emplace_back("landscape");
    }

    if (!(built.state.spawn_keys == tree.spawn_keys)) {
        found.emplace_back("spawn keys");
    }

    return found;
}

// Finalizes every recording in `directory` from S2 and compares with S3;
// the number checked.
std::size_t check_recordings(const std::filesystem::path& directory) {
    std::size_t checked = 0;

    for (const auto& path : recordings_in(directory)) {
        INFO(path.filename().string());
        const Bytes bytes = file_bytes(path);
        if (pointer_file(bytes)) {
            continue;
        }

        const auto match = recording::decode(bytes);
        REQUIRE(match.has_value());
        REQUIRE(match.value().before_tree.has_value());
        auto built = at_finalize(match.value());
        REQUIRE(built.has_value());
        finalize_match_data(built.value());
        const auto differences = differences_at_tree(built.value(), match.value());
        for (const std::string& different : differences) {
            UNSCOPED_INFO(different);
        }

        CHECK(differences.empty());
        CHECK(built.value().state.unported.parts.empty());
        ++checked;
    }

    return checked;
}

}  // namespace

TEST_CASE("every recorded match finalizes from WA.exe's S2 to WA.exe's S3", "[dataset][setup]") {
    // Outside the CHECK: a missing dataset skips the case.
    const std::filesystem::path recordings = wh::testing::recordings();
    CHECK(check_recordings(recordings) == 27);
    const std::size_t replays = check_recordings(recordings / "setup");
    if (replays == 0) {
        SKIP("the replay recordings are pointer files, not their content");
    }

    CHECK(replays == 8);
}

namespace {

// A small open map, 40 by 20 pixels, with nothing under the water.
std::unique_ptr<BuiltMatch> small_match(std::int32_t logic_version) {
    auto built = std::make_unique<BuiltMatch>();
    built->settings.logic_version = logic_version;
    built->settings.match_seed = 0x1234;
    MatchSetup& setup = built->state.setup;
    setup.map_width = 40;
    setup.map_height = 20;
    built->state.landscape.mask = {.width = 40, .height = 20, .stride = 8, .rows = Bytes(160)};
    return built;
}

}  // namespace

TEST_CASE("an open map reaches 2046 pixels past its sides, a bordered one stops at them", "[setup][finalize]") {
    auto built = small_match(500);
    finalize_match_data(*built);
    const MatchSetup& open = built->state.setup;
    CHECK(open.map_left.raw() == static_cast<std::int32_t>(0xF8020000));
    CHECK(open.map_top.raw() == static_cast<std::int32_t>(0xF8020000));
    CHECK(open.map_right.raw() == (40 + 2046) << 16);
    CHECK(open.side_limit == 40 + 10580);
    CHECK(open.rain_height == 696);

    built = small_match(500);
    built->settings.indestructible_border = 1;
    finalize_match_data(*built);
    CHECK(built->state.setup.map_left.raw() == 0);
    CHECK(built->state.setup.map_top.raw() == 0x20000);
    CHECK(built->state.setup.map_right.raw() == 40 << 16);

    // Below logic -1 a bordered map is two pixels narrower on each side, and
    // below 51 the side limit is the standard map's.
    built = small_match(-2);
    built->settings.indestructible_border = 1;
    finalize_match_data(*built);
    CHECK(built->state.setup.map_left.raw() == 0x20000);
    CHECK(built->state.setup.map_right.raw() == (40 << 16) - 0x20000);
    CHECK(built->state.setup.side_limit == 12500);
    // and a rain starts the map's height above it.
    CHECK(built->state.setup.rain_height == 20);
    CHECK(built->state.data.frame.unknown_1 == 1792);
    CHECK(built->state.data.handles.capacity == 256);
}

TEST_CASE("the water sits at its share of the map's height, never above it from logic 378", "[setup][finalize]") {
    auto built = small_match(500);
    built->state.setup.water_bottom_percent = 25;
    finalize_match_data(*built);
    const FrameBlock& frame = built->state.data.frame;
    CHECK(frame.water_level == 15);
    CHECK(frame.water_level_copy == 15);
    CHECK(frame.unknown_1 == 2048);
    CHECK(built->state.data.handles.capacity == 1024);
    // The camera's floor is 160 pixels below the water, 40 more for a worm.
    CHECK(frame.lowest_spawn_y == 15 + 160 + 40);

    built = small_match(377);
    built->state.setup.water_bottom_percent = 150;
    finalize_match_data(*built);
    CHECK(built->state.data.frame.water_level == -10);
    built = small_match(378);
    built->state.setup.water_bottom_percent = 150;
    finalize_match_data(*built);
    CHECK(built->state.data.frame.water_level == 0);
}

TEST_CASE("the camera floor saturates from logic 287 and wraps past 0x8000 pixels", "[setup][finalize]") {
    auto built = small_match(287);
    built->state.setup.map_height = 32600;
    finalize_match_data(*built);
    CHECK(built->state.data.frame.lowest_spawn_y == 0x7FD7 + 40);
    built = small_match(286);
    built->state.setup.map_height = 32600;
    finalize_match_data(*built);
    CHECK(built->state.data.frame.lowest_spawn_y == 32600 + 160 + 40);
    // A floor whose 16.16 value wraps negative falls to 768 pixels under the
    // map's top (compared signed).
    built = small_match(500);
    built->state.setup.map_height = 0x8000;
    finalize_match_data(*built);
    CHECK(built->state.data.frame.lowest_spawn_y == static_cast<std::int16_t>(0xFB02) + 40);
}

TEST_CASE("finalizing seeds the generators and stocks the bags and the panel", "[setup][finalize]") {
    const auto built = small_match(500);
    built->settings.team_count = 1;
    built->settings.roster[0].worm_count = 1;
    built->settings.roster[0].worms[0].health = 100;
    built->settings.crate_weapon_percent = 40;
    built->settings.drop_excludes_super_sheep = 1;
    built->settings.indestructible_terrain = 1;
    built->state.transient.sync.ready = 1;
    finalize_match_data(*built);
    const MatchState& state = built->state;
    CHECK(state.data.random.match_random == 0x1234);
    CHECK(state.data.random.secondary_random == 0x1234);
    CHECK(state.transient.placement_random.state() == 0x1234);
    CHECK(state.data.random.excluded_drop_kind_shift == 1);
    CHECK(state.data.random.bags[6].remaining == 100);
    CHECK(built->settings.crate_other_percent == 60);
    CHECK(state.landscape.indestructible);
    CHECK(state.transient.sync.ready == 0);
    // The cursor in the map's middle.
    CHECK(state.transient.cursor.x.raw() == state.setup.map_width * 0x8000);
    CHECK(state.transient.cursor.y.raw() == state.setup.map_height * 0x8000);
    CHECK(state.transient.standings.alliances.count == 1);
    CHECK(state.data.teams.teams[0].total_health == 100);
    CHECK(state.settings.team_count == 1);
}

TEST_CASE("more than ten alliances leave the weapon table unbuilt and are noted", "[setup][finalize]") {
    auto const built = small_match(500);
    built->settings.alliance_count = 11;
    finalize_match_data(*built);
    CHECK(
        std::ranges::contains(built->state.unported.parts, std::string_view("alliance rows past the settings block")));
    CHECK(built->state.setup.weapons[1].hotkey_group == 0);
}

TEST_CASE("the worms are placed as the scheme says, on the spawn keys when a team has no player", "[setup][finalize]") {
    auto built = small_match(500);
    built->settings.worm_placement = 1;
    built->settings.team_count = 2;
    finalize_match_data(*built);
    CHECK(built->state.setup.worm_placement == PlacementRule::BY_HAND);

    built = small_match(500);
    built->settings.worm_placement = 1;
    built->settings.team_count = 2;
    built->settings.roster[1].player = -1;
    finalize_match_data(*built);
    CHECK(built->state.setup.worm_placement == PlacementRule::SPAWN_KEYS_ONLY);
}
