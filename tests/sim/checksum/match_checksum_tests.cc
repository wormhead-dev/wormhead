// SPDX-License-Identifier: GPL-3.0-or-later
// The match checksum (replay-tests.md R1): record 0's hash plus the collision
// mask's. On every recording WA.exe made, wh-sim's checksum of the state
// before the first step is the start checksum WA.exe took (a replay's command
// 9), and playing a parity match through wh-sim takes every sync point WA.exe
// took, at the same frame and with the same hash.
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/match.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::file_bytes;
using wh::sim::testing::pointer_file;
using wh::sim::testing::recordings_in;
using wh::sim::testing::TestMatch;
using Bytes = std::vector<std::uint8_t>;

namespace {

Landscape landscape_of(std::int32_t width, std::int32_t height, std::size_t stride, Bytes rows) {
    Landscape landscape;
    landscape.mask = {.width = width, .height = height, .stride = stride, .rows = std::move(rows)};
    return landscape;
}

void put_word(Bytes& bytes, std::uint32_t value) {
    for (std::size_t at = 0; at < 4; ++at) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * at)));
    }
}

void put_zone(Bytes& bytes, const std::optional<WormheadMapRegion>& zone) {
    bytes.push_back(zone ? 1 : 0);
    const WormheadMapRegion region = zone.value_or(WormheadMapRegion{});
    put_word(bytes, static_cast<std::uint32_t>(region.left));
    put_word(bytes, static_cast<std::uint32_t>(region.top));
    put_word(bytes, static_cast<std::uint32_t>(region.right));
    put_word(bytes, static_cast<std::uint32_t>(region.bottom));
}

// Plays a parity match through wh-sim and checks each step's sync point
// against WA.exe's: the first way they differ, or nothing. `sync_points`
// counts the ones that agreed.
std::optional<std::string> sync_difference(const recording::Recording& match, std::size_t& sync_points) {
    auto state = recording::starting_state(match);
    if (!state.has_value()) {
        return "no starting state";
    }

    for (std::size_t index = 0; index < match.steps.size(); ++index) {
        const recording::Step& expected = match.steps[index];
        if (expected.before) {
            state = recording::state_of(match, *expected.before);

            if (!state.has_value()) {
                return std::format("step {}: no state to take over", index + 1);
            }
        }

        before_recorded_step(*state);
        step(*state, expected.commands, expected.input);
        std::optional<recording::SyncPoint> taken;

        if (took_sync_point(*state)) {
            taken = recording::SyncPoint{.frame = state->data.frame.frame, .hash = match_checksum(*state)};
        }

        if (taken != expected.sync) {
            const auto describe = [](const std::optional<recording::SyncPoint>& sync) {
                return sync ? std::format("frame {} hash {:#010x}", sync->frame, sync->hash) : std::string("none");
            };
            return std::format("step {}: wh-sim's sync point {}, WA.exe's {}", index + 1, describe(taken),
                               describe(expected.sync));
        }

        if (taken) {
            ++sync_points;
        }
    }

    return std::nullopt;
}

// wh-sim's checksum of the state the recording starts from is WA.exe's
// start checksum.
void check_start_checksum(const recording::Recording& match) {
    REQUIRE(match.start_checksum.has_value());
    const auto state = recording::starting_state(match);
    REQUIRE(state.has_value());
    CHECK(match_checksum(state.value()) == match.start_checksum.value());
}

}  // namespace

TEST_CASE("the landscape's checksum sums the mask rows' whole bytes, one bit a pixel", "[match checksum]") {
    // 20 pixels: two whole bytes a row; the half-filled third and the padding
    // up to the stride stay out.
    const Landscape landscape = landscape_of(20, 2, 4, Bytes{1, 2, 0xAA, 0xBB, 3, 4, 0xCC, 0xDD});
    CHECK(landscape_checksum(landscape) == hash_bytes(Bytes{1, 2}) + hash_bytes(Bytes{3, 4}));
}

TEST_CASE("a mask with no rows or a negative size hashes as nothing", "[match checksum]") {
    CHECK(landscape_checksum(Landscape{}) == 0u);
    CHECK(landscape_checksum(landscape_of(-8, 2, 1, Bytes{5, 6})) == 0u);
    CHECK(landscape_checksum(landscape_of(8, -2, 1, Bytes{5, 6})) == 0u);
}

TEST_CASE("the match checksum is record 0's hash plus the landscape's", "[match checksum]") {
    TestMatch match({2, 1});
    match.state.landscape = landscape_of(16, 1, 2, Bytes{7, 9});
    const std::uint32_t record = hash_bytes(write_state(match.state).hashed);
    CHECK(match_checksum(match.state) == record + hash_bytes(Bytes{7, 9}));

    // Record 1 and the state outside the stream do not count.
    match.state.transient.sync.ready = 1;
    match.state.spawn_keys.entries = {{.key = 1, .weight = 1}};
    CHECK(match_checksum(match.state) == record + hash_bytes(Bytes{7, 9}));

    // A hashed value does.
    ++match.state.data.frame.frame;
    CHECK(match_checksum(match.state) != record + hash_bytes(Bytes{7, 9}));
}

TEST_CASE("the checksum includes the WORMHEAD rules only under the WORMHEAD logic version", "[match checksum]") {
    TestMatch match({2, 1});
    const std::uint32_t wa_without = match_checksum(match.state);
    const WormheadRules ghost{.ghost_worms = true};

    // At WA's logic version the rule state stays out of the checksum.
    match.state.wormhead_rules = ghost;
    CHECK(match_checksum(match.state) == wa_without);
    match.state.wormhead_rules = WormheadRules{};
    CHECK(match_checksum(match.state) == wa_without);

    // At WORMHEAD's, no rule state or no active rule adds nothing.
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules.reset();
    const std::uint32_t wormhead_without = match_checksum(match.state);
    match.state.wormhead_rules = WormheadRules{};
    CHECK(match_checksum(match.state) == wormhead_without);

    // An active rule enters it, deterministically.
    match.state.wormhead_rules = ghost;
    const std::uint32_t ghost_checksum = match_checksum(match.state);
    CHECK(ghost_checksum != wormhead_without);
    CHECK(match_checksum(match.state) == ghost_checksum);

    // Every field and optional part takes part: zones, community, fog and
    // water too.
    match.state.wormhead_rules =
        WormheadRules{.game_mode = WormheadGameMode::RACE,
                      .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                      .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                      .ghost_worms = true,
                      .community = {.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                                    .require_attack_from_rope = true,
                                    .attack_target = WormheadAttackTargetRule::NOT_LAST},
                      .map = {.spawn_zone = WormheadMapRegion{.left = 1, .top = 2, .right = 3, .bottom = 4},
                              .finish_zone = WormheadMapRegion{.left = 5, .top = 6, .right = 7, .bottom = 8}},
                      .fog_of_war = WormheadFogOfWarRule{.radius = 12, .cell_size = 4, .line_of_sight = false},
                      .rising_water = WormheadRisingWaterRule{.first_turn = 2, .interval = 3, .rise_pixels = 4}};
    const std::uint32_t all_checksum = match_checksum(match.state);
    CHECK(all_checksum != wormhead_without);
    CHECK(all_checksum != ghost_checksum);
    CHECK(match_checksum(match.state) == all_checksum);
}

TEST_CASE("every WORMHEAD rule field enters the checksum's rules part", "[match checksum]") {
    TestMatch match({2, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules.reset();
    const std::uint32_t rules_part = match_checksum(match.state);
    const auto checksum_of = [&](const WormheadRules& rules) {
        match.state.wormhead_rules = rules;
        return match_checksum(match.state);
    };

    const WormheadRules all{.game_mode = WormheadGameMode::RACE,
                            .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                            .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                            .ghost_worms = true,
                            .community = {.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                                          .require_attack_from_rope = true,
                                          .attack_target = WormheadAttackTargetRule::NOT_LAST},
                            .map = {.spawn_zone = WormheadMapRegion{.left = 1, .top = 2, .right = 3, .bottom = 4},
                                    .finish_zone = WormheadMapRegion{.left = 5, .top = 6, .right = 7, .bottom = 8}},
                            .fog_of_war = WormheadFogOfWarRule{.radius = 12, .cell_size = 4, .line_of_sight = false},
                            .rising_water = WormheadRisingWaterRule{.first_turn = 2, .interval = 3, .rise_pixels = 4}};
    const std::uint32_t all_checksum = checksum_of(all);
    REQUIRE(all_checksum != rules_part);

    const auto changed = [&](auto change) {
        WormheadRules rules = all;
        change(rules);
        return rules;
    };

    struct Mutation {
        const char* name;
        WormheadRules rules;
    };

    const std::vector<Mutation> mutations{
        {"game_mode", changed([](WormheadRules& rules) { rules.game_mode = WormheadGameMode::STANDARD; })},
        {"turn_mode", changed([](WormheadRules& rules) { rules.turn_mode = WormheadTurnMode::SEQUENTIAL; })},
        {"turn_end", changed([](WormheadRules& rules) { rules.turn_end = WormheadTurnEndPolicy::SETTLE; })},
        {"ghost_worms", changed([](WormheadRules& rules) { rules.ghost_worms = false; })},
        {"crate_before_attack",
         changed([](WormheadRules& rules) { rules.community.crate_before_attack = WormheadCrateBeforeAttack::OFF; })},
        {"require_attack_from_rope",
         changed([](WormheadRules& rules) { rules.community.require_attack_from_rope = false; })},
        {"attack_target",
         changed([](WormheadRules& rules) { rules.community.attack_target = WormheadAttackTargetRule::OFF; })},
        {"spawn left", changed([](WormheadRules& rules) { rules.map.spawn_zone.value().left += 1; })},
        {"spawn top", changed([](WormheadRules& rules) { rules.map.spawn_zone.value().top += 1; })},
        {"spawn right", changed([](WormheadRules& rules) { rules.map.spawn_zone.value().right += 1; })},
        {"spawn bottom", changed([](WormheadRules& rules) { rules.map.spawn_zone.value().bottom += 1; })},
        {"finish left", changed([](WormheadRules& rules) { rules.map.finish_zone.value().left += 1; })},
        {"finish top", changed([](WormheadRules& rules) { rules.map.finish_zone.value().top += 1; })},
        {"finish right", changed([](WormheadRules& rules) { rules.map.finish_zone.value().right += 1; })},
        {"finish bottom", changed([](WormheadRules& rules) { rules.map.finish_zone.value().bottom += 1; })},
        {"spawn absent", changed([](WormheadRules& rules) { rules.map.spawn_zone.reset(); })},
        {"finish absent", changed([](WormheadRules& rules) { rules.map.finish_zone.reset(); })},
        {"fog absent", changed([](WormheadRules& rules) { rules.fog_of_war.reset(); })},
        {"fog radius", changed([](WormheadRules& rules) { rules.fog_of_war.value().radius += 1; })},
        {"fog cell_size", changed([](WormheadRules& rules) { rules.fog_of_war.value().cell_size += 1; })},
        {"fog line_of_sight", changed([](WormheadRules& rules) { rules.fog_of_war.value().line_of_sight = true; })},
        {"water absent", changed([](WormheadRules& rules) { rules.rising_water.reset(); })},
        {"water first_turn", changed([](WormheadRules& rules) { rules.rising_water.value().first_turn += 1; })},
        {"water interval", changed([](WormheadRules& rules) { rules.rising_water.value().interval += 1; })},
        {"water rise_pixels", changed([](WormheadRules& rules) { rules.rising_water.value().rise_pixels += 1; })},
    };
    for (const Mutation& mutation : mutations) {
        INFO(mutation.name);
        const std::uint32_t checksum = checksum_of(mutation.rules);
        CHECK(checksum != all_checksum);
        CHECK(checksum_of(mutation.rules) == checksum);
    }

    // Each optional part's presence is serialized even when its value is the
    // default.
    const WormheadRules plain{.ghost_worms = true};
    const std::uint32_t plain_checksum = checksum_of(plain);
    const auto optional_changed = [&](auto change) {
        WormheadRules rules = plain;
        change(rules);
        return rules;
    };
    CHECK(checksum_of(optional_changed([](WormheadRules& rules) { rules.map.spawn_zone = WormheadMapRegion{}; })) !=
          plain_checksum);
    CHECK(checksum_of(optional_changed([](WormheadRules& rules) { rules.map.finish_zone = WormheadMapRegion{}; })) !=
          plain_checksum);
    CHECK(checksum_of(optional_changed([](WormheadRules& rules) { rules.fog_of_war = WormheadFogOfWarRule{}; })) !=
          plain_checksum);
    CHECK(checksum_of(optional_changed([](WormheadRules& rules) { rules.rising_water = WormheadRisingWaterRule{}; })) !=
          plain_checksum);

    // The rules part's bytes and order are fixed: the contribution is the
    // fields in this sequence.
    Bytes expected;
    expected.push_back(static_cast<std::uint8_t>(all.game_mode));
    expected.push_back(static_cast<std::uint8_t>(all.turn_mode));
    expected.push_back(static_cast<std::uint8_t>(all.turn_end));
    expected.push_back(static_cast<std::uint8_t>(all.ghost_worms));
    expected.push_back(static_cast<std::uint8_t>(all.community.crate_before_attack));
    expected.push_back(static_cast<std::uint8_t>(all.community.require_attack_from_rope));
    expected.push_back(static_cast<std::uint8_t>(all.community.attack_target));
    put_zone(expected, all.map.spawn_zone);
    put_zone(expected, all.map.finish_zone);
    const WormheadFogOfWarRule fog = all.fog_of_war.value();
    expected.push_back(1);
    put_word(expected, static_cast<std::uint32_t>(fog.radius));
    put_word(expected, static_cast<std::uint32_t>(fog.cell_size));
    expected.push_back(static_cast<std::uint8_t>(fog.line_of_sight));
    const WormheadRisingWaterRule water = all.rising_water.value();
    expected.push_back(1);
    put_word(expected, static_cast<std::uint32_t>(water.first_turn));
    put_word(expected, static_cast<std::uint32_t>(water.interval));
    put_word(expected, static_cast<std::uint32_t>(water.rise_pixels));
    put_word(expected, match.state.scheduled_rises);
    const std::uint32_t contribution = all_checksum - rules_part;
    CHECK(contribution == hash_bytes(expected));
    CHECK(contribution == 0xCBAC644Cu);
}

TEST_CASE("the rises a match has had are in its checksum with rising water alone", "[match checksum]") {
    TestMatch match({2, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    const auto checksum_after = [&](std::uint32_t rises) {
        match.state.scheduled_rises = rises;
        return match_checksum(match.state);
    };

    match.state.wormhead_rules = WormheadRules{.rising_water = WormheadRisingWaterRule{}};
    CHECK(checksum_after(0) != checksum_after(1));
    CHECK(checksum_after(1) == checksum_after(1));
    match.state.wormhead_rules = WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS};
    CHECK(checksum_after(0) == checksum_after(1));
}

TEST_CASE("a step takes a sync point when the turn's worm has acted, and the next does not", "[match checksum]") {
    TestMatch match({1, 1});
    CHECK_FALSE(took_sync_point(match.state));

    match.state.transient.sync.ready = 1;
    step(match.state, {});
    CHECK(took_sync_point(match.state));
    CHECK(match.state.transient.sync.snapshot_frame == match.state.data.frame.frame);

    step(match.state, {});
    CHECK_FALSE(took_sync_point(match.state));
}

TEST_CASE("an older snapshot, or none at this frame, is no sync point", "[match checksum]") {
    TestMatch match({1, 1});
    match.state.data.frame.frame = 40;
    match.state.transient.sync.snapshot_frame = 40;
    CHECK_FALSE(took_sync_point(match.state));
    match.state.transient.sync.snapshot_taken = 1;
    CHECK(took_sync_point(match.state));
    match.state.transient.sync.snapshot_frame = 39;
    CHECK_FALSE(took_sync_point(match.state));
}

TEST_CASE("every parity match's starting state has WA.exe's start checksum", "[match checksum][dataset]") {
    const auto files = recordings_in(wh::testing::recordings());
    REQUIRE(files.size() == 27);

    for (const auto& path : files) {
        INFO(path.filename().string());
        const auto match = recording::decode(file_bytes(path));
        REQUIRE(match.has_value());
        check_start_checksum(match.value());
    }
}

TEST_CASE("every replay recorded at frame 0 has its start checksum in wh-sim", "[match checksum][dataset]") {
    const auto files = recordings_in(wh::testing::recordings() / "setup");
    REQUIRE(files.size() == 8);

    for (const auto& path : files) {
        INFO(path.filename().string());
        const Bytes bytes = file_bytes(path);
        if (pointer_file(bytes)) {
            SKIP("the replay recordings are pointer files, not their content");
        }

        const auto match = recording::decode(bytes);
        REQUIRE(match.has_value());
        check_start_checksum(match.value());
    }
}

TEST_CASE("every parity match takes WA.exe's sync points in wh-sim", "[match checksum][dataset]") {
    std::size_t sync_points = 0;

    for (const auto& path : recordings_in(wh::testing::recordings())) {
        INFO(path.filename().string());
        const auto match = recording::decode(file_bytes(path));
        REQUIRE(match.has_value());

        if (const auto failure = sync_difference(match.value(), sync_points)) {
            FAIL(failure.value());
        }
    }

    INFO(std::format("{} sync points", sync_points));
    CHECK(sync_points > 0);
}
