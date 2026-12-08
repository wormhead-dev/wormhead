// SPDX-License-Identifier: GPL-3.0-or-later
// The scheme's expansion (setup/scheme_expansion.hh): the emulation
// bucket the playback picks, the strength tables, the weapons' parameters
// and the rules. The whole expansion was checked against
// WA.exe's on every replay and on fuzzed headers; these cases pin each
// branch.
#include <wh/sim/setup/scheme_expansion.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

std::uint8_t byte_at(const SettingsBlock& settings, std::size_t offset) {
    return std::to_integer<std::uint8_t>(std::as_bytes(std::span(&settings, 1))[offset]);
}

std::uint16_t word_at(const SettingsBlock& settings, std::size_t offset) {
    return static_cast<std::uint16_t>(byte_at(settings, offset) | byte_at(settings, offset + 1) << 8);
}

constexpr std::size_t BUCKET = 0xD9B1;
constexpr std::size_t MATCHED = 0xD9B2;
constexpr std::size_t FROM_RECORD = 0xD9B3;
constexpr std::size_t PIXEL_BUG = 0xD9B0;

struct Case {
    MatchRequest request;
    std::unique_ptr<PreMatch> match = std::make_unique<PreMatch>();

    explicit Case(std::int32_t logic) {
        request.host.rubberworm_emulation = 0;
        match->settings.logic_version = logic;
        match->settings.plays_recording = 1;
        match->settings.build = -1;
    }

    [[nodiscard]] std::expected<void, SetupStop> run() const { return expand_scheme(request, *match); }

    [[nodiscard]] const SettingsBlock& settings() const { return match->settings; }
};

// The bucket for a recording of `build` (no participants) at `stamp`. An
// override (scheme byte 0x10B bit 0) keeps it past the compatibility
// overrides, which clear a bucket that overrides nothing.
std::uint8_t bucket_for(std::int32_t build, std::uint64_t stamp, std::int32_t logic = 400) {
    Case c(logic);
    c.request.host.rubberworm_emulation = stamp;
    c.match->settings.build = build;
    c.match->scheme[0x10B] = 1;
    REQUIRE(c.run().has_value());
    return byte_at(c.settings(), BUCKET);
}

}  // namespace

TEST_CASE("the emulation switch off leaves no bucket; a build names a family", "[setup][expansion]") {
    CHECK(bucket_for(29, 0) == 0);
    CHECK(bucket_for(29, 2, 70) == 1);
    CHECK(bucket_for(57, 2, 70) == 2);
    CHECK(bucket_for(148, 2, 80) == 1);
    CHECK(bucket_for(148, 2, 82) == 2);
    CHECK(bucket_for(150, 2, 81) == 1);
    CHECK(bucket_for(150, 2, 82) == 2);
    CHECK(bucket_for(1000, 2) == 0);  // no family: no bucket
    // Families 5 to 8 climb a ladder of build times.
    CHECK(bucket_for(152, 0x4CD58719) == 0);
    CHECK(bucket_for(152, 0x4CD5871A) == 3);
    CHECK(bucket_for(152, 0x4CDC1901) == 5);
    CHECK(bucket_for(152, 0x4CE1EB37) == 11);
    CHECK(bucket_for(152, 0x1'0000'0000) == 11);
    CHECK(bucket_for(152, 0xFFFF'FFFF'0000'0000) == 0);
    CHECK(bucket_for(165, 0x4CE2D6EE) == 12);
    CHECK(bucket_for(165, 0x5079B5C9) == 24);
    CHECK(bucket_for(165, 0x4CE2D6ED) == 0);
    CHECK(bucket_for(354, 0x50ED40B8) == 25);
    CHECK(bucket_for(354, 0x50F48E26) == 33);
    CHECK(bucket_for(354, 0x50ED40B7) == 0);
    CHECK(bucket_for(446, 0x51488EE1) == 33);
    CHECK(bucket_for(447, 0x520D2139) == 34);
    CHECK(bucket_for(447, 0x51488EE0) == 0);
}

TEST_CASE("the family follows the local participant, the header's build or the logic version", "[setup][expansion]") {
    const auto with_participant = [](std::int8_t local) {
        Case c(80);
        c.request.host.rubberworm_emulation = 2;
        c.match->scheme[0x10B] = 1;
        c.match->settings.participant_count = 1;
        c.match->settings.local_participant = local;
        c.match->settings.participants[0].build = 57;
        REQUIRE(c.run().has_value());
        return byte_at(c.settings(), BUCKET);
    };
    CHECK(with_participant(0) == 2);
    CHECK(with_participant(-1) == 0);

    for (const auto& [logic, expected] :
         {std::pair{71, 0}, std::pair{72, 1}, std::pair{76, 1}, std::pair{77, 0}, std::pair{82, 2}}) {
        CHECK(bucket_for(-1, 2, logic) == expected);
    }

    Case live(76);
    live.match->settings.plays_recording = 0;
    live.request.host.rubberworm_emulation = 2;
    REQUIRE(live.run().has_value());
    CHECK(byte_at(live.settings(), BUCKET) == 0);
}

TEST_CASE("with the switch at 1 the recording's time picks the rung", "[setup][expansion]") {
    Case c(400);
    c.request.host.rubberworm_emulation = 1;
    c.match->settings.build = 165;
    c.match->scheme[0x10B] = 1;
    c.request.history = {{.time = 0x4D23B85B, .kind = 0}};
    REQUIRE(c.run().has_value());
    CHECK(byte_at(c.settings(), BUCKET) == 17);
    Case no_history(400);
    no_history.request.host.rubberworm_emulation = 1;
    no_history.match->settings.build = 165;
    REQUIRE(no_history.run().has_value());
    CHECK(byte_at(no_history.settings(), BUCKET) == 0);  // 1 is below the ladder
    Case no_family(400);
    no_family.request.host.rubberworm_emulation = 1;
    no_family.request.history = {{.time = 0x4D23B85B, .kind = 0}};
    REQUIRE(no_family.run().has_value());
    CHECK(byte_at(no_family.settings(), BUCKET) == 0);
}

TEST_CASE("the scheme can ask for the logic version a family had", "[setup][expansion]") {
    const auto asked = [](std::int32_t build, std::uint64_t stamp, std::uint8_t low, std::uint8_t high) {
        Case c(500);
        c.request.host.rubberworm_emulation = stamp;
        c.match->settings.build = build;
        c.match->scheme[0x103] = low;
        c.match->scheme[0xDB] = high;
        REQUIRE(c.run().has_value());
        return std::pair{c.settings().logic_version, byte_at(c.settings(), MATCHED)};
    };
    CHECK(asked(29, 2, 0, 0) == std::pair{500, std::uint8_t{0}});
    CHECK(asked(29, 2, 70, 0) == std::pair{70, std::uint8_t{1}});
    CHECK(asked(29, 2, 90, 0) == std::pair{76, std::uint8_t{1}});
    CHECK(asked(148, 2, 90, 0) == std::pair{90, std::uint8_t{1}});
    CHECK(byte_at(
              [] {
                  Case c(500);
                  c.request.host.rubberworm_emulation = 2;
                  c.match->settings.build = 148;
                  REQUIRE(c.run().has_value());
                  return c.match->settings;
              }(),
              FROM_RECORD) == 0);  // the compat overrides clear it with no override
    CHECK(asked(446, 0x51488EE1, 0x2C, 0x01) == std::pair{300, std::uint8_t{1}});
    CHECK(asked(446, 0x51488EE1, 0x2D, 0x01) == std::pair{500, std::uint8_t{0}});
    CHECK(asked(446, 0x51488EE1, 0, 0) == std::pair{500, std::uint8_t{0}});
    // The oldest rung of family 5 does not ask.
    CHECK(asked(152, 0x4CD5871A, 70, 0) == std::pair{500, std::uint8_t{0}});
}

TEST_CASE("build 165 recordings get the pixel-bug emulation when the host asks", "[setup][expansion]") {
    const auto emulated = [](std::int32_t px, bool plays, std::uint8_t participants, std::int8_t local,
                             std::int32_t build) {
        Case c(500);
        c.request.host.px_bug_emulation = px;
        c.match->settings.plays_recording = plays ? 1 : 0;
        c.match->settings.participant_count = participants;
        c.match->settings.local_participant = local;
        c.match->settings.participants[0].build = build;
        c.match->settings.build = build;
        REQUIRE(c.run().has_value());
        return byte_at(c.settings(), PIXEL_BUG);
    };
    CHECK(emulated(1, true, 1, 0, 165) == 1);
    CHECK(emulated(1, true, 1, 0, 164) == 0);
    CHECK(emulated(1, true, 1, -1, 165) == 0);
    CHECK(emulated(1, true, 0, 0, 165) == 1);
    CHECK(emulated(1, true, 0, 0, 166) == 0);
    CHECK(emulated(1, false, 0, 0, 165) == 0);
    CHECK(emulated(0, true, 0, 0, 165) == 0);
}

TEST_CASE("the strengths follow the logic version", "[setup][expansion]") {
    const auto strength = [](std::int32_t logic, std::uint8_t index) {
        Case const c(logic);
        c.match->scheme[0x25] = index;  // the first weapon's strength
        REQUIRE(c.run().has_value());
        return c.settings().weapon_parameters[0x5];  // its strength at 100 %
    };
    CHECK(strength(500, 2) == 0x64);
    CHECK(strength(500, 0xFF) == 0);  // before the table: zeros
    CHECK(strength(29, 4) == 0x78);
    CHECK(strength(29, 8) == 50);    // tier C starts 8 on
    CHECK(strength(29, 0xFF) == 0);  // before logic 29's tables: zeros
    CHECK(strength(43, 0x14) == 0);  // past the tables: zeros
    const auto stops = [](std::int32_t logic, std::uint8_t index) {
        Case const c(logic);
        c.match->scheme[0x25] = index;
        const auto stopped = c.run();
        return !stopped.has_value() && stopped.error().blocker == SetupBlocker::UNPORTED;
    };
    CHECK(stops(29, 5));     // between logic 29's tiers
    CHECK(stops(29, 0x40));  // past logic 29's tables
    CHECK(stops(34, 0x14));  // logic 34, 41 and 42 read other data past the tables
    CHECK(stops(41, 0x14));
    CHECK(stops(42, 0x15));
    CHECK_FALSE(stops(42, 0x13));
}

TEST_CASE("team weapons rewrite the scheme; the upgrades their weapons", "[setup][expansion]") {
    Case const team(-3);
    team.match->scheme[0x22] = 1;
    REQUIRE(team.run().has_value());
    CHECK(team.match->scheme[0xB9] == 2);
    CHECK(team.match->scheme[0xB6] == 2);  // below logic -2
    Case const newer(500);
    newer.match->scheme[0x22] = 1;
    REQUIRE(newer.run().has_value());
    CHECK(newer.match->scheme[0xB6] == 1);

    Case const upgraded(500);

    for (const std::size_t option : {std::size_t{0x1E}, std::size_t{0x1F}, std::size_t{0x20}, std::size_t{0x21}}) {
        upgraded.match->scheme[option] = 1;
    }

    REQUIRE(upgraded.run().has_value());
    CHECK(upgraded.settings().weapon_parameters[0x32] == 80);   // grenade
    CHECK(upgraded.settings().weapon_parameters[0x47] == 50);
    CHECK(upgraded.settings().weapon_parameters[0x4C] == 100);  // banana
    CHECK(upgraded.settings().weapon_parameters[0x6E] == 40);   // shotgun
    CHECK(upgraded.settings().weapon_parameters[0x17A] == 50);   // longbow
}

TEST_CASE("below logic -2 the split strengths are larger", "[setup][expansion]") {
    Case const old(-3);
    old.match->scheme[0x35] = 2;
    REQUIRE(old.run().has_value());
    CHECK(old.settings().weapon_parameters[0x3C] == 30);   // 100 * 30 / 100
    CHECK(old.settings().weapon_parameters[0x3D] == 100);
    CHECK(old.settings().weapon_parameters[0x3E] == 10);
    Case const current(0);
    current.match->scheme[0x35] = 2;
    REQUIRE(current.run().has_value());
    CHECK(current.settings().weapon_parameters[0x3C] == 20);
    CHECK(current.settings().weapon_parameters[0x3E] == 0);
}

TEST_CASE("scheme bytes 0x85, 0xAD, 0x81 and 0xC1 pick their parameters", "[setup][expansion]") {
    const auto with = [](std::size_t offset, std::uint8_t value, std::int32_t logic = 500) {
        auto c = std::make_unique<Case>(logic);
        c->match->scheme[offset] = value;
        REQUIRE(c->run().has_value());
        return c;
    };
    CHECK(with(0x85, 0)->settings().weapon_parameters[0x117] == 70);
    CHECK(with(0x85, 1)->settings().weapon_parameters[0x117] == 80);
    CHECK(with(0x85, 2)->settings().weapon_parameters[0x118] == 1);
    CHECK(with(0x85, 3)->settings().weapon_parameters[0x116] == 3);
    CHECK(with(0x85, 9)->settings().weapon_parameters[0x116] == 0xFF);
    CHECK(with(0x136, 1)->settings().weapon_parameters[0x118] == 0);
    CHECK(with(0xAD, 9)->settings().weapon_parameters[0x12A] == 0x64);  // at most 2
    CHECK(word_at(with(0x81, 0xFE)->settings(), offsetof(SettingsBlock, girder_reach)) == 0xFF38);  // signed
    CHECK(with(0xC1, 9)->settings().weapon_parameters[0x164] == 4);
    CHECK(with(0xC1, 4)->settings().weapon_parameters[0x164] == 30);
    CHECK(with(0xC1, 9, 76)->settings().weapon_parameters[0x164] == 30);
}

TEST_CASE("the rules after the weapons", "[setup][expansion]") {
    Case c(77);
    c.match->scheme[0x09] = 2;
    c.match->scheme[0x04] = 1;
    c.match->scheme[0x17] = 0xFB;  // wind -5
    c.match->scheme[0x16] = 0xFE;  // sign-extended
    c.match->scheme[0x130] = 0x40;
    c.match->scheme[0x0A] = 1;
    c.match->scheme[0x13C] = 7;
    c.match->scheme[0x0B] = 3;
    c.match->scheme[0x135] = 0xFF;
    c.match->scheme[0x134] = 0xFF;
    c.request.blood_default = 2;
    c.request.rope_knock_default = 3;
    REQUIRE(c.run().has_value());
    const SettingsBlock& s = c.settings();
    CHECK(s.worm_select == WormSelect::RANDOM);
    CHECK(word_at(s, offsetof(SettingsBlock, replay_damage)) == 350);
    CHECK(byte_at(s, offsetof(SettingsBlock, replay_kills)) == 3);
    CHECK(word_at(s, offsetof(SettingsBlock, round_seconds)) == 5);
    CHECK(word_at(s, offsetof(SettingsBlock, turn_seconds)) == 0xFFFE);
    CHECK(byte_at(s, offsetof(SettingsBlock, friction_from_percent)) ==
          0);  // 0x40 does not survive the percent's round trip
    CHECK(word_at(s, offsetof(SettingsBlock, sudden_death_health_drop)) == 7);
    CHECK(byte_at(s, offsetof(SettingsBlock, sudden_death_ends_round)) == 1);
    CHECK(byte_at(s, offsetof(SettingsBlock, water_rise_per_turn)) == 45);
    CHECK(byte_at(s, offsetof(SettingsBlock, hit_particles)) == 50);
    CHECK(byte_at(s, offsetof(SettingsBlock, worm_push_percent)) == 60);

    Case const d(76);
    d.match->scheme[0x09] = 2;
    d.match->scheme[0x17] = 3;
    d.match->scheme[0x0A] = 2;
    d.match->scheme[0x135] = 9;
    d.match->scheme[0x134] = 8;
    REQUIRE(d.run().has_value());
    CHECK(d.settings().worm_select == WormSelect::CHOSEN);
    CHECK(word_at(d.settings(), offsetof(SettingsBlock, replay_damage)) == 25000);
    CHECK(word_at(d.settings(), offsetof(SettingsBlock, round_seconds)) == 180);
    CHECK(word_at(d.settings(), offsetof(SettingsBlock, sudden_death_health_drop)) == 0xFFFF);
    CHECK(byte_at(d.settings(), offsetof(SettingsBlock, friction_from_percent)) == 1);  // 0: the round trip holds
    CHECK(byte_at(d.settings(), offsetof(SettingsBlock, hit_particles)) == 9);
    CHECK(byte_at(d.settings(), offsetof(SettingsBlock, worm_push_percent)) == 8);

    for (const auto& [event, ends] : {std::pair{3, 0}, std::pair{0, 1}}) {
        Case const e(500);
        e.match->scheme[0x0A] = static_cast<std::uint8_t>(event);
        e.match->scheme[0x09] = 0;
        REQUIRE(e.run().has_value());
        CHECK(byte_at(e.settings(), offsetof(SettingsBlock, no_team_draw_after_delay)) == ends);
    }

    Case const f(70);
    f.match->scheme[0x09] = 0;
    REQUIRE(f.run().has_value());
    CHECK(f.settings().worm_select == WormSelect::IN_ORDER);
}

TEST_CASE("scheme byte 0x11 is a turn-time switch or a turn time", "[setup][expansion]") {
    const auto mode = [](std::uint8_t value, std::uint8_t retreat, std::int32_t logic = 500) {
        auto const c = std::make_unique<Case>(logic);
        c->match->scheme[0x11] = value;
        c->match->scheme[0x12] = retreat;
        c->match->scheme[0x13] = 6;
        REQUIRE(c->run().has_value());
        const SettingsBlock& s = c->settings();
        return std::array<std::uint8_t, 4>{byte_at(s, offsetof(SettingsBlock, placed_objects)),
                                           byte_at(s, offsetof(SettingsBlock, placed_object_kind)),
                                           byte_at(s, offsetof(SettingsBlock, placed_mine_fuse)),
                                           byte_at(s, offsetof(SettingsBlock, dud_mines))};
    };
    CHECK(mode(0, 4) == std::array<std::uint8_t, 4>{0, 0, 0xFF, 0});
    CHECK(mode(0, 2) == std::array<std::uint8_t, 4>{0, 0, 2, 0});
    CHECK(mode(1, 2) == std::array<std::uint8_t, 4>{8, 0, 2, 6});
    CHECK(mode(5, 4) == std::array<std::uint8_t, 4>{8, 2, 0xFF, 6});
    CHECK(mode(2, 2) == std::array<std::uint8_t, 4>{8, 1, 3, 0});
    CHECK(mode(3, 2) == std::array<std::uint8_t, 4>{0, 0, 3, 0});
    CHECK(mode(4 * 10 + 1, 2) == std::array<std::uint8_t, 4>{8, 0, 2, 6});
    CHECK(mode(4 * 40 + 2, 2) == std::array<std::uint8_t, 4>{70, 1, 2, 6});
    CHECK(mode(4 * 50 + 3, 2) == std::array<std::uint8_t, 4>{140, 2, 2, 6});
    CHECK(mode(4 * 63 + 1, 2) == std::array<std::uint8_t, 4>{250, 0, 2, 6});
    CHECK(mode(4 * 10 + 1, 2, 57) == std::array<std::uint8_t, 4>{0, 0, 3, 0});
    CHECK(mode(4 * 10, 2) == std::array<std::uint8_t, 4>{0, 0, 3, 0});
    CHECK(mode(4 * 1 + 2, 2) == std::array<std::uint8_t, 4>{0, 0, 3, 0});
}

TEST_CASE("the crates' chances share out a fourth kind from logic 498", "[setup][expansion]") {
    const auto crates = [](std::uint8_t weapon, std::uint8_t health, std::uint8_t utility, std::uint8_t fourth,
                           std::int32_t logic) {
        Case const c(logic);
        c.match->scheme[0x0C] = weapon;
        c.match->scheme[0x0E] = health;
        c.match->scheme[0x10] = utility;
        c.match->scheme[0x138] = fourth;
        REQUIRE(c.run().has_value());
        const SettingsBlock& s = c.settings();
        return std::array<std::uint8_t, 5>{byte_at(s, offsetof(SettingsBlock, crate_weapon_percent)),
                                           byte_at(s, offsetof(SettingsBlock, crate_health_percent)),
                                           byte_at(s, offsetof(SettingsBlock, crate_utility_percent)),
                                           byte_at(s, offsetof(SettingsBlock, crate_other_percent)),
                                           byte_at(s, offsetof(SettingsBlock, crate_other_percent_kept))};
    };
    CHECK(crates(60, 30, 10, 0xFF, 500) == std::array<std::uint8_t, 5>{20, 10, 3, 0, 0});
    CHECK(crates(60, 0, 0, 40, 500) == std::array<std::uint8_t, 5>{30, 0, 0, 20, 1});
    CHECK(crates(60, 0, 0, 40, 497) == std::array<std::uint8_t, 5>{60, 0, 0, 40, 1});
    CHECK(crates(60, 0, 0, 0, 500) == std::array<std::uint8_t, 5>{60, 0, 0, 0, 1});
    CHECK(crates(0, 0, 0xF0, 0xFF, 500) == std::array<std::uint8_t, 5>{0, 0, 0xF0, 0, 0});  // none counted: 1
}
