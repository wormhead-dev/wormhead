// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/settings_block.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>

namespace wh::sim {

namespace {

void read_rosters(const SettingsBlock& block, Settings& settings) {
    settings.team_count = block.team_count;
    settings.alliance_count = block.alliance_count;
    settings.first_alliance = block.first_alliance;

    for (std::size_t alliance = 0; alliance < settings.alliance_opening_team.size(); ++alliance) {
        settings.alliance_opening_team[alliance] = block.alliances[alliance].opening_team;
    }

    for (std::size_t team = 0; team < settings.roster.size(); ++team) {
        const RosterRecord& record = block.roster[team];
        RosterTeam& roster = settings.roster[team];
        roster.player = record.player;
        roster.speech_bank = record.speech_bank;
        roster.passive = record.passive;
        roster.alliance = record.alliance;
        roster.worm_count = record.worm_count;

        for (std::size_t worm = 0; worm < roster.must_survive.size(); ++worm) {
            roster.must_survive[worm] = record.worms[worm].must_survive;
        }
    }

    settings.local_player = block.local_player;
}

void read_physics(const SettingsBlock& block, Settings& settings) {
    settings.fall_damage = block.fall_damage;
    settings.fall_damage_shown_whole = block.fall_damage_shown_whole != 0;
    settings.hit_refreshes_fall_damage = block.hit_refreshes_fall_damage != 0;
    settings.hit_particles = block.hit_particles;
    settings.roof_without_border = block.indestructible_border != 0;
    settings.worm_push_percent = block.worm_push_percent;
    settings.girder_reach = block.girder_reach;
    settings.girders_overlap = block.girders_overlap != 0;
    settings.girder_cursor_kept_close = block.girder_cursor_kept_close != 0;
    settings.pixel_bug = block.pixel_bug != 0;
    settings.friendly_phasing = block.friendly_phasing;
    settings.enemy_phasing = block.enemy_phasing;
    settings.walk_pause = block.walk_pause;
    settings.roof_mode = block.roof_mode;
    settings.terrain_overlap_phasing = block.terrain_overlap_phasing != 0;
    settings.max_speed = block.max_speed;
    settings.max_rope_speed = block.max_rope_speed;
    settings.rope_aim_unlimited = block.rope_aim_unlimited != 0;
    settings.early_emulation = block.early_emulation != 0;
    settings.bounce = block.bounce;
    settings.air_drag = block.air_drag;
    settings.air_drag_on_worms = block.air_drag_on_worms != 0;
    settings.wind_push = block.wind_push;
    settings.wind_push_on_worms = block.wind_push_on_worms != 0;
    settings.wind_delivery = block.wind_delivery;
    settings.centre_pushes = block.centre_pushes != 0;
    settings.field_gravity = block.field_gravity;
    settings.capture_idle_position = block.capture_idle_position != 0;
    settings.crate_health = block.crate_health;
    settings.super_weapons_available = block.super_weapons_available != 0;
    settings.withholds_super_sheep = block.withholds_super_sheep != 0;
    settings.hidden_crates = block.hidden_crates != 0;
    settings.dud_mines = block.dud_mines != 0;
    settings.max_mines = block.max_mines;
    settings.max_fires = block.max_fires;
    settings.fire_turn_cooling = block.fire_turn_cooling;
    settings.fire_burn_cooling = block.fire_burn_cooling;
    settings.drops_past_shot_limit = block.drops_past_shot_limit != 0;
    settings.jet_pack_speed_limit = static_cast<std::int32_t>(block.jet_pack_speed_limit);
    settings.drill_push_carries_speed = block.drill_push_carries_speed != 0;
    settings.instant_utilities = block.instant_utilities != 0;
    settings.replay_damage = block.replay_damage;
    settings.replay_kills = block.replay_kills;
    settings.impact_slide_threshold = block.impact_slide_threshold;
    settings.impact_on_floor = block.impact_on_floor != 0;
    settings.skim_policy = block.skim_policy;
    settings.bounce_probe = block.bounce_probe != 0;
    settings.periodic_weapon_drops = block.periodic_weapon_drops != 0;
    settings.weapon_options = block.weapon_options;
    settings.entity_friction = block.entity_friction;
    settings.friction_from_percent = block.friction_from_percent != 0;
    settings.friction_percent = block.friction_percent;
    settings.projectiles_start_awake = block.projectiles_start_awake != 0;
    settings.explosions_push_projectiles = block.explosions_push_projectiles != 0;
    settings.aim_wraps = block.aim_wraps != 0;
    settings.aim_snap_after_shot = block.aim_snap_after_shot;
    settings.charge_falls_back = block.charge_falls_back != 0;
    settings.aim_limits_off = block.aim_limits_off != 0;
    settings.long_fuses = block.long_fuses != 0;
    settings.anti_lock_aim = block.anti_lock_aim != 0;
}

void read_turns(const SettingsBlock& block, Settings& settings) {
    settings.start_wait_seconds = block.start_wait_seconds;
    settings.lag_wait_seconds = block.lag_wait_seconds;
    settings.turn_seconds = block.turn_seconds;
    settings.retreat_seconds = block.retreat_seconds;
    settings.min_retreat_seconds = block.min_retreat_seconds;
    settings.retreat_on_timeout = block.retreat_on_timeout != 0;
    settings.shots_keep_turn = block.shots_keep_turn != 0;
    settings.hurt_keeps_turn = block.hurt_keeps_turn != 0;
    settings.ready_seconds = block.ready_seconds;
    settings.worm_select = block.worm_select;
    settings.worm_select_until_sudden_death = block.worm_select_until_sudden_death != 0;
    settings.worm_select_after_moving = block.worm_select_after_moving != 0;
    settings.worm_choice_keeps_wait = block.worm_choice_keeps_wait != 0;
    settings.round_ends_with_turn = block.round_ends_with_turn != 0;
    settings.cure_scope = block.cure_scope;
    settings.jet_pack_release_stands = block.jet_pack_release_stands != 0;
    settings.super_weapons = block.super_weapons;
    settings.win_condition = block.win_condition;
    settings.round_time_exact = block.round_time_exact != 0;
    settings.sudden_death_ends_round = block.sudden_death_ends_round != 0;
    settings.water_rise_per_turn = block.water_rise_per_turn;
    settings.sudden_death_health_drop = block.sudden_death_health_drop;
    settings.gravity = block.gravity;
    settings.utility_turn_limit = block.utility_turn_limit;
    settings.utilities_stack = block.utilities_stack != 0;
    settings.crate_limit = block.crate_limit;
    settings.drops_after_shot = block.drops_after_shot;
    settings.last_worm_leaves_weapons = block.last_worm_leaves_weapons != 0;
    // WA.exe reads the maximum wind signed; Settings keeps the word's
    // bits.
    settings.max_wind = static_cast<std::uint16_t>(block.max_wind);
    settings.fixed_wind = block.fixed_wind != 0;
    settings.wind_bias = block.wind_bias;
    settings.plays_recording = block.plays_recording != 0;
    settings.recorded_online = block.recorded_online != 0;
    settings.peers = block.peers != 0;
    settings.control_rules = block.control_rules;
    settings.container_format = block.container_format;
    settings.header_format = block.header_format;
    settings.participant_count = block.participant_count;
    settings.local_participant = block.local_participant;

    for (std::size_t participant = 0; participant < settings.participant_versions.size(); ++participant) {
        settings.participant_versions[participant] = block.participants[participant].engine_version;
    }

    settings.event_queue_count = block.event_queue_count;
    settings.setup_queue_count = block.setup_queue_count;
}

}  // namespace

SettingsBlock settings_block_of(std::span<const std::uint8_t, sizeof(SettingsBlock)> bytes) {
    // One copy straight into the result: the block is 56 KB, and a second
    // buffer for std::bit_cast would double what this takes of the caller's
    // stack, which the engine step's caller may already use a lot of.
    SettingsBlock block;
    std::memcpy(&block, bytes.data(), sizeof(SettingsBlock));
    return block;
}

std::array<std::uint8_t, sizeof(SettingsBlock)> bytes_of(const SettingsBlock& block) {
    return std::bit_cast<std::array<std::uint8_t, sizeof(SettingsBlock)>>(block);
}

Settings settings_of(const SettingsBlock& block) {
    Settings settings;
    settings.logic_version = block.logic_version;
    settings.weapon_drop_flags_hidden = block.weapon_drop_flags_hidden != 0;
    settings.emulation_bucket = block.emulation_bucket;
    // The tracked-object table is written when SettingsBlock::bounce is set and
    // the wind mode, less 2, is 0x21 or more unsigned.
    settings.tracked_objects = block.bounce != 0 && static_cast<std::uint32_t>(settings.emulation_bucket - 2) >= 0x21;
    settings.timer_waits_for_worm = block.timer_waits_for_worm != 0;
    settings.no_team_draw_after_delay = block.no_team_draw_after_delay != 0;
    settings.menu_without_draw = block.menu_without_draw != 0;
    settings.menu_without_sudden_death = block.menu_without_sudden_death != 0;
    read_physics(block, settings);
    read_rosters(block, settings);
    read_turns(block, settings);
    return settings;
}

std::int32_t map_number(const SettingsBlock& block) {
    std::array<std::uint8_t, 4> bytes{};
    std::ranges::copy_n(block.map_name.begin(), 4, bytes.begin());
    return std::bit_cast<std::int32_t>(bytes);
}

}  // namespace wh::sim
