// SPDX-License-Identifier: GPL-3.0-or-later
// The version overrides (setup/scheme_expansion.hh): the extended options,
// the logic version's mode, the emulation bucket's overrides and the
// round rules. They were checked against WA.exe's on every replay and on
// fuzzed headers; these cases pin each branch. Offsets are the settings
// block's.
#include <wh/sim/setup/scheme_expansion.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

std::uint8_t byte_at(const SettingsBlock& settings, std::size_t offset) {
    return std::to_integer<std::uint8_t>(std::as_bytes(std::span(&settings, 1))[offset]);
}

std::uint32_t dword_at(const SettingsBlock& settings, std::size_t offset) {
    std::uint32_t value = 0;

    for (std::size_t byte = 0; byte < 4; ++byte) {
        value |= static_cast<std::uint32_t>(byte_at(settings, offset + byte)) << (8 * byte);
    }

    return value;
}

void put(SettingsBlock& settings, std::size_t offset, std::uint8_t value) {
    std::as_writable_bytes(std::span(&settings, 1))[offset] = std::byte{value};
}

constexpr std::size_t BUCKET = 0xD9B1;
constexpr std::size_t MATCHED = 0xD9B2;
constexpr std::size_t FROM_RECORD = 0xD9B3;

struct SchemeByte {
    std::size_t offset;
    std::uint8_t value;
};

std::unique_ptr<PreMatch> run(std::int32_t logic, std::uint8_t emulation_bucket_at = 0,
                              std::initializer_list<SchemeByte> scheme = {}) {
    auto match = std::make_unique<PreMatch>();
    match->settings.logic_version = logic;
    put(match->settings, BUCKET, emulation_bucket_at);

    for (const SchemeByte& byte : scheme) {
        match->scheme[byte.offset] = byte.value;
    }

    apply_compat_overrides(*match);
    return match;
}

}  // namespace

TEST_CASE("the extended options land in the rules, some defaulted by the logic version", "[setup][compat]") {
    auto const old = run(13, 0,
                         {{0x144, 1},
                          {0x14A, 0x80},
                          {0x14B, 0x80},
                          {0x14C, 0x80},
                          {0x151, 0x80},
                          {0x168, 0x80},
                          {0x169, 0x80},
                          {0x189, 0x80},
                          {0x153, 0x10}});
    CHECK(old->settings.teams_stock_alliance == -1);
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, control_rules)) == 9);
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, explosions_push_projectiles)) == 0);  // 0x80: logic 78
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, hidden_crates)) == 0);  // 0x80: from logic 80
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, late_mine_fuse)) == 0);
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, drill_push_carries_speed)) == 0);  // 0x80: logic 93
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, rope_aim_unlimited)) == 0);  // 0x80: below logic -2
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, drops_past_shot_limit)) == 0);  // 0x80: below logic -1
    CHECK(byte_at(old->settings, offsetof(SettingsBlock, terrain_overlap_phasing)) == 1);  // 0x80: below logic 484
    CHECK(dword_at(old->settings, offsetof(SettingsBlock, fire_turn_cooling)) == 8);  // halved below logic 92
    CHECK(dword_at(old->settings, offsetof(SettingsBlock, max_mines)) == 24);

    auto const newer = run(484, 0,
                           {{0x144, 1},
                            {0x14A, 0x80},
                            {0x14B, 0x80},
                            {0x151, 0x80},
                            {0x168, 0x80},
                            {0x169, 0x80},
                            {0x189, 0x80},
                            {0x153, 0x10},
                            {0x14C, 7}});
    CHECK(newer->settings.teams_stock_alliance == 0);
    CHECK(byte_at(newer->settings, offsetof(SettingsBlock, control_rules)) == 10);
    CHECK(byte_at(newer->settings, offsetof(SettingsBlock, hidden_crates)) == 1);
    CHECK(byte_at(newer->settings, offsetof(SettingsBlock, late_mine_fuse)) == 7);
    CHECK(byte_at(newer->settings, offsetof(SettingsBlock, terrain_overlap_phasing)) == 0);
    CHECK(dword_at(newer->settings, offsetof(SettingsBlock, fire_turn_cooling)) == 0x10);
    CHECK(dword_at(newer->settings, offsetof(SettingsBlock, max_mines)) == 250);
    CHECK(byte_at(newer->settings, BUCKET) == 0);  // below 486 no bucket is given

    CHECK(run(14)->settings.teams_stock_alliance == 1);
    CHECK(byte_at(run(78, 0, {{0x14A, 0x80}})->settings, offsetof(SettingsBlock, explosions_push_projectiles)) == 1);
    CHECK(byte_at(run(93, 0, {{0x151, 0x80}})->settings, offsetof(SettingsBlock, drill_push_carries_speed)) == 1);
    CHECK(byte_at(run(-3, 0, {{0x168, 0x80}, {0x169, 0x80}})->settings, offsetof(SettingsBlock, rope_aim_unlimited)) ==
          1);
    CHECK(byte_at(run(-2, 0, {{0x169, 0x80}})->settings, offsetof(SettingsBlock, drops_past_shot_limit)) == 1);
    CHECK(byte_at(run(486)->settings, BUCKET) == 35);
    CHECK(byte_at(run(486, 1)->settings, BUCKET) == 0);  // a bucket that overrides nothing is cleared
}

TEST_CASE("the logic version's mode adjusts the rules", "[setup][compat]") {
    const auto at = [](std::int32_t logic, std::size_t offset) { return byte_at(run(logic)->settings, offset); };
    // The first logic version of each mode (wh/ids/version_mode.hh).
    CHECK(at(0, 0xD963) == 0);     // plain
    CHECK(at(11, 0xD963) == 1);    // batty rope 1
    CHECK(at(12, 0xD963) == 2);    // batty rope 2
    CHECK(at(15, 0xD952) == 100);  // rope push, batty rope 3
    CHECK(at(15, 0xD963) == 3);
    CHECK(at(36, 0xD963) == 5);    // rope push, batty rope 5
    CHECK(at(86, 0xD963) == 6);    // rope push, batty rope 6
    CHECK(at(108, 0xD963) == 7);   // rope push, batty rope 7
    CHECK(at(138, 0xD963) == 8);   // rope push, batty rope 8
    CHECK(at(232, 0xD963) == 9);   // rope push, batty rope 9
    CHECK(at(39, 0xD98C) == 1);    // RubberWorm
    CHECK(at(39, 0xD964) == 1);
    CHECK(at(39, 0xD971) == 1);
    CHECK(at(39, 0xD961) == 1);
    CHECK(at(40, 0xD963) == 5);    // RubberWorm with batty rope: its batty rope
    CHECK(at(40, 0xD965) == 0xFF);
    CHECK(at(40, 0xD964) == 2);
    CHECK(dword_at(run(46)->settings, offsetof(SettingsBlock, max_speed)) == 0xFFE00000);  // RubberWorm, slower
    CHECK(dword_at(run(46)->settings, offsetof(SettingsBlock, max_rope_speed)) == 0xFFF00000);
    CHECK(dword_at(run(69)->settings, offsetof(SettingsBlock, max_speed)) == 0x00200000);  // RubberWorm, faster
    CHECK(dword_at(run(69)->settings, offsetof(SettingsBlock, jet_pack_speed_limit)) == 0x50000);
    CHECK(at(69, 0xD98C) == 0);
    CHECK(at(69, 0xD95E) == 1);
    CHECK(dword_at(run(75)->settings, offsetof(SettingsBlock, max_speed)) == 0xFFE00000);  // RubberWorm, faster rope
    CHECK(at(88, 0xD98C) == 1);                                 // RubberWorm, faster rope 6
    CHECK(at(110, 0xD98C) == 1);                                // RubberWorm, faster rope 7
    CHECK(at(140, 0xD98C) == 1);                                // RubberWorm, faster rope 8
    CHECK(at(234, 0xD98C) == 1);                                // RubberWorm, faster rope 9
    CHECK(dword_at(run(25)->settings, offsetof(SettingsBlock, frame_time_scale)) == 0x18000);  // one and a half speed
    CHECK(at(99, 0xD95C) == 2);  // phasing 2
    CHECK(at(105, 0xD95D) == 1);  // phasing 1
    CHECK(at(112, 0xD95D) == 3);  // enemy phasing 3
    CHECK(at(112, 0xD961) == 1);
    CHECK(at(-1, 0xD963) == 0);  // plain below 0
}

TEST_CASE("each emulation bucket takes its own overrides and the older buckets'", "[setup][compat]") {
    // Bucket 24 takes every step.
    auto const all = run(500, 24,
                         {{0xDF, 7},
                          {0x10F, 1},
                          {0x10B, 0xFF},
                          {0xE3, 0xFF},
                          {0xEB, 0x1F},
                          {0xEF, 2},
                          {0x11F, 0x05},
                          {0x123, 3},
                          {0x113, 3},
                          {0x117, 5},
                          {0x11B, 1},
                          {0xFB, 4},
                          {0x107, 50},
                          {0xFF, 9}});
    const SettingsBlock& s = all->settings;
    CHECK(byte_at(s, offsetof(SettingsBlock, worm_push_percent)) == 7);
    CHECK(byte_at(s, offsetof(SettingsBlock, worm_select_after_moving)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, long_fuses)) == 1);
    CHECK(dword_at(s, offsetof(SettingsBlock, max_rope_speed)) == 0);
    CHECK(byte_at(s, offsetof(SettingsBlock, world_weapons_kept)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, charge_falls_back)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, aim_wraps)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, anti_lock_aim)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, weapons_kept)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, explosions_push_projectiles)) == 1);
    CHECK(dword_at(s, offsetof(SettingsBlock, max_fires)) == 200);
    CHECK(byte_at(s, offsetof(SettingsBlock, round_rules)) == 1);  // the selector 0x1F >> 5 = 0, plus 1
    CHECK(byte_at(s, offsetof(SettingsBlock, wind_delivery)) == 1);
    CHECK(dword_at(s, offsetof(SettingsBlock, field_gravity)) == (5 * 0x4000 + 1) / 3);
    CHECK(byte_at(s, offsetof(SettingsBlock, periodic_weapon_drops)) == 1);
    CHECK(dword_at(s, offsetof(SettingsBlock, bounce)) == (3 * 0x10101 + 1) >> 8);
    CHECK(dword_at(s, offsetof(SettingsBlock, air_drag)) == (3U << 16) / 1530);
    CHECK(byte_at(s, offsetof(SettingsBlock, air_drag_on_worms)) == 1);
    CHECK(dword_at(s, offsetof(SettingsBlock, wind_push)) == (5 * 0x10101 + 1) >> 8);
    CHECK(byte_at(s, offsetof(SettingsBlock, wind_push_on_worms)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, capture_idle_position)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, crate_limit)) == 4);
    CHECK(byte_at(s, offsetof(SettingsBlock, friction_percent)) == 50);
    CHECK(dword_at(s, offsetof(SettingsBlock, entity_friction)) == (50U << 16) / 100);
    CHECK(byte_at(s, offsetof(SettingsBlock, friction_from_percent)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, drops_after_shot)) == 9);
    CHECK(byte_at(s, offsetof(SettingsBlock, hud_lowered)) == 1);  // because SettingsBlock::drops_after_shot is set
    CHECK(byte_at(s, offsetof(SettingsBlock, shots_keep_turn)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, hurt_keeps_turn)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, timer_waits_for_worm)) == 0);
    CHECK(s.weapon_parameters[0x118] == 0);
    CHECK(byte_at(s, BUCKET) == 24);

    // Buckets 25 and 26 do not take the 0x80 bit of 0x10B.
    CHECK(byte_at(run(500, 25, {{0x10B, 0x80}})->settings, offsetof(SettingsBlock, long_fuses)) == 0);
    CHECK(byte_at(run(500, 22, {{0x10B, 0x80}})->settings, offsetof(SettingsBlock, long_fuses)) == 1);
    // 0xE3 of 0xFF is 0.
    CHECK(dword_at(run(500, 19, {{0xE3, 2}})->settings, offsetof(SettingsBlock, max_rope_speed)) == 0x20000);
    // The round-rule selector by bucket.
    CHECK(byte_at(run(500, 13, {{0xEB, 0xF0}})->settings, offsetof(SettingsBlock, round_rules)) == 1);
    CHECK(byte_at(run(500, 16, {{0xEB, 0xF0}})->settings, offsetof(SettingsBlock, round_rules)) == 2);
    CHECK(byte_at(run(500, 18, {{0xEB, 0x50}})->settings, offsetof(SettingsBlock, round_rules)) == 3);
    CHECK(byte_at(run(500, 18, {{0xEB, 0x70}})->settings, offsetof(SettingsBlock, round_rules)) == 1);
    CHECK(byte_at(run(500, 21, {{0xEB, 0xF0}})->settings, offsetof(SettingsBlock, round_rules)) == 8);
    // Buckets 9 and 25 clear SettingsBlock::bounce, unless the bucket came from
    // a version record, which clears SettingsBlock::wind_delivery instead.
    CHECK(dword_at(run(500, 9, {{0x123, 3}, {0x170, 1}})->settings, offsetof(SettingsBlock, bounce)) == 0);
    CHECK(dword_at(run(500, 25, {{0x10B, 1}, {0x170, 1}})->settings, offsetof(SettingsBlock, bounce)) == 0);
    auto const record = std::make_unique<PreMatch>();
    record->settings.logic_version = 500;
    put(record->settings, BUCKET, 9);
    put(record->settings, FROM_RECORD, 1);
    record->scheme[0x17E] = 5;
    record->scheme[0x10B] = 1;
    apply_compat_overrides(*record);
    CHECK(byte_at(record->settings, offsetof(SettingsBlock, wind_delivery)) == 0);
    CHECK(byte_at(record->settings, FROM_RECORD) == 1);
    // No override: the bucket and its record flag are cleared.
    auto const none = std::make_unique<PreMatch>();
    none->settings.logic_version = 500;
    put(none->settings, BUCKET, 9);
    put(none->settings, FROM_RECORD, 1);
    apply_compat_overrides(*none);
    CHECK(byte_at(none->settings, BUCKET) == 0);
    CHECK(byte_at(none->settings, FROM_RECORD) == 0);
    // A matched bucket keeps itself.
    auto const kept = std::make_unique<PreMatch>();
    kept->settings.logic_version = 500;
    put(kept->settings, BUCKET, 9);
    put(kept->settings, MATCHED, 1);
    apply_compat_overrides(*kept);
    CHECK(byte_at(kept->settings, BUCKET) == 9);

    // Every other bucket and the step it starts at.
    for (const int lower : {1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 14, 15, 17, 20, 23, 34}) {
        CHECK(byte_at(run(500, static_cast<std::uint8_t>(lower), {{0x10B, 1}})->settings, BUCKET) == lower);
    }
}

TEST_CASE("scheme byte 0x11F is a setting in one of two encodings", "[setup][compat]") {
    const auto encoded = [](std::uint8_t value, std::uint8_t emulation_bucket_at) {
        auto const match = run(500, emulation_bucket_at, {{0x11F, value}});
        return std::array<std::uint32_t, 3>{byte_at(match->settings, offsetof(SettingsBlock, wind_delivery)),
                                            dword_at(match->settings, offsetof(SettingsBlock, field_gravity)),
                                            byte_at(match->settings, offsetof(SettingsBlock, centre_pushes))};
    };
    CHECK(encoded(0x45, 1) == std::array<std::uint32_t, 3>{1, static_cast<std::uint32_t>((-58 * 0x4000 - 1) / 3), 0});
    CHECK(encoded(0x85, 1) == std::array<std::uint32_t, 3>{2, 5 * 0x2000, 1});  // the low mask below bucket 3
    CHECK(encoded(0xFF, 10) == std::array<std::uint32_t, 3>{3, 0xFFF40000, 1});  // -1 * 0xC0000; mask 0x20
    CHECK(encoded(0x85, 10) == std::array<std::uint32_t, 3>{2, 5 * 0x2000, 0});
    CHECK(encoded(0x85, 9) == std::array<std::uint32_t, 3>{1, (5 * 0x4000 + 1) / 3, 0});  // bucket 9: the first form
}

TEST_CASE("the round-rule selector rewrites the round's rules", "[setup][compat]") {
    const auto rules = [](std::uint8_t selector) {
        auto const match = run(500, 0, {{0x18D, selector}});
        const SettingsBlock& s = match->settings;
        return std::array<std::uint8_t, 4>{s.weapon_parameters[0x148], s.weapon_parameters[0x150],
                                           s.weapon_parameters[0x158], s.weapon_parameters[0x165]};
    };
    CHECK(rules(0) == std::array<std::uint8_t, 4>{0, 0, 0, 0});
    CHECK(rules(1) == std::array<std::uint8_t, 4>{0, 10, 0, 12});
    CHECK(rules(2) == std::array<std::uint8_t, 4>{0, 10, 0, 10});
    CHECK(rules(3) == std::array<std::uint8_t, 4>{25, 5, 20, 5});
    CHECK(rules(4) == std::array<std::uint8_t, 4>{25, 0, 20, 5});
    CHECK(rules(5) == std::array<std::uint8_t, 4>{25, 5, 25, 5});
    CHECK(rules(6) == std::array<std::uint8_t, 4>{0, 10, 0, 12});
}
