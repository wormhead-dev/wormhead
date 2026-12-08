// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/roster_record.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/setup_fields.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

// A settings block's bytes, all zero but what `change` sets.
template <typename Change>
std::vector<std::uint8_t> scheme_with(Change change) {
    auto block = std::make_unique<SettingsBlock>();
    change(*block);
    const auto bytes = bytes_of(*block);
    return {bytes.begin(), bytes.end()};
}

// A recording's setup fields, all zero but what `change` sets.
template <typename Change>
std::vector<std::uint8_t> setup_fields_with(Change change) {
    SetupFields fields;
    change(fields);
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(SetupFields)>>(fields);
    return {bytes.begin(), bytes.end()};
}

}  // namespace

TEST_CASE("the scheme's fields land in the settings", "[scheme]") {
    const auto scheme = scheme_with([](SettingsBlock& block) {
        block.logic_version = 400;
        block.weapon_drop_flags_hidden = 1;
        block.timer_waits_for_worm = 1;
        block.no_team_draw_after_delay = 1;
        block.fall_damage = 7;
        block.fall_damage_shown_whole = 1;
        block.hit_refreshes_fall_damage = 1;
        block.hit_particles = 25;
        block.walk_pause = -2;
        block.max_speed = 0x50000;
        block.replay_damage = 300;
        block.impact_slide_threshold = -1;
        block.entity_friction = 0x4000;
        block.team_count = 2;
        block.alliance_count = 2;
        block.first_alliance = -1;
        block.alliances[1].opening_team = 1;
        RosterRecord& second = block.roster[1];
        second.player = -1;
        second.speech_bank = 4;
        second.passive = 1;
        second.alliance = 1;
        second.worm_count = 3;
        second.worms[2].must_survive = 1;
        block.local_player = 1;
        block.turn_seconds = 45;
        block.sudden_death_health_drop = -1;
        block.gravity = 0x3D70;
        block.crate_limit = 5;
        block.last_worm_leaves_weapons = 1;
        block.max_wind = 100;
        block.recorded_online = 1;
        block.setup_queue_count = 9;
    });
    const Settings settings = settings_from_scheme(scheme);
    CHECK(settings.logic_version == 400);
    CHECK(settings.weapon_drop_flags_hidden);
    CHECK(settings.timer_waits_for_worm);
    CHECK(settings.no_team_draw_after_delay);
    CHECK(settings.fall_damage == 7);
    CHECK(settings.fall_damage_shown_whole);
    CHECK(settings.hit_refreshes_fall_damage);
    CHECK(settings.hit_particles == 25);
    CHECK(settings.walk_pause == -2);
    CHECK(settings.max_speed == 0x50000);
    CHECK(settings.replay_damage == 300);
    CHECK(settings.impact_slide_threshold == -1);
    CHECK(settings.entity_friction == 0x4000);
    CHECK(settings.team_count == 2);
    CHECK(settings.alliance_count == 2);
    CHECK(settings.first_alliance == -1);
    CHECK(settings.alliance_opening_team[1] == 1);
    CHECK(settings.roster[1].player == -1);
    CHECK(settings.roster[1].speech_bank == 4);
    CHECK(settings.roster[1].passive == 1);
    CHECK(settings.roster[1].alliance == 1);
    CHECK(settings.roster[1].worm_count == 3u);
    CHECK(settings.roster[1].must_survive[2] == 1);
    CHECK(settings.roster[0].alliance == 0);
    CHECK(settings.local_player == 1);
    CHECK(settings.turn_seconds == 45);
    CHECK(settings.sudden_death_health_drop == -1);
    CHECK(settings.gravity == 0x3D70);
    CHECK(settings.crate_limit == 5);
    CHECK(settings.last_worm_leaves_weapons);
    CHECK(settings.max_wind == 100);
    CHECK(settings.recorded_online);
    CHECK_FALSE(settings.plays_recording);
    CHECK(settings.setup_queue_count == 9);
}

TEST_CASE("the tracked-object table follows its switch and the emulation bucket", "[scheme]") {
    CHECK_FALSE(settings_from_scheme(scheme_with([](SettingsBlock&) {})).tracked_objects);

    // The emulation bucket less 2 is compared unsigned: 0 and 1 wrap round to large
    // values, 2..34 are below 0x21.
    for (const auto& [mode, tracked] : {std::pair{0, true}, std::pair{1, true}, std::pair{2, false},
                                        std::pair{34, false}, std::pair{35, true}, std::pair{-1, true}}) {
        const Settings settings = settings_from_scheme(scheme_with([mode](SettingsBlock& block) {
            block.bounce = 1;
            block.emulation_bucket = static_cast<std::int8_t>(mode);
        }));
        CHECK(settings.emulation_bucket == mode);
        CHECK(settings.tracked_objects == tracked);
    }
}

TEST_CASE("the setup's plain fields come from the recording's setup fields", "[scheme]") {
    const auto fields = setup_fields_with([](SetupFields& set) {
        set.weapon_rules_version = 484;
        set.local_player = 2;
        set.has_border = 1;
        set.map_left = 0x10000;
        set.map_right = 0x7800000;
        set.map_top = -0x20000;
        set.map_width = 1920;
        set.loose_worm_order = 1;
        set.standings_weigh_health = 1;
        set.announce_events = 1;
        set.plural_speech = 1;
        set.plain_team_names = 1;
        set.pickups_after_damage = 1;
        set.select_worm_super = 1;
        set.control_rules = 9;
        set.has_display = 1;
    });

    MatchSetup setup;
    setup.map_width = 7;
    read_setup_fields(setup, fields);
    CHECK(setup.weapon_rules_version == 484);
    CHECK(setup.local_player == 2);
    CHECK(setup.has_border);
    CHECK(setup.map_left == Fixed::from_int(1));
    CHECK(setup.map_right == Fixed::from_int(1920));
    CHECK(setup.map_top == Fixed::from_int(-2));
    CHECK(setup.map_width == 1920);
    CHECK(setup.loose_worm_order == 1);
    CHECK(setup.standings_weigh_health == 1);
    CHECK(setup.announce_events == 1);
    CHECK(setup.plural_speech == 1);
    CHECK(setup.plain_team_names == 1);
    CHECK(setup.pickups_after_damage == 1);
    CHECK(setup.select_worm_super == 1);
    CHECK(setup.control_rules == 9);
    CHECK(setup.has_display);
}
