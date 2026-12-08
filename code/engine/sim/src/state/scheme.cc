// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/scheme.hh>

#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/setup_fields.hh>

#include <cassert>

namespace wh::sim {

static_assert(SCHEME_SIZE == sizeof(SettingsBlock));

Settings settings_from_scheme(std::span<const std::uint8_t> scheme_bytes) {
    assert(scheme_bytes.size() >= SCHEME_SIZE);
    return settings_of(settings_block_of(scheme_bytes.first<sizeof(SettingsBlock)>()));
}

void read_setup_fields(MatchSetup& setup, std::span<const std::uint8_t> field_bytes) {
    const SetupFields fields = setup_fields_of(field_bytes);
    setup.weapon_rules_version = fields.weapon_rules_version;
    setup.local_player = fields.local_player;
    setup.worm_placement = fields.worm_placement;
    setup.has_border = fields.has_border != 0;
    setup.water_bottom_percent = fields.water_bottom_percent;
    setup.map_height = fields.map_height;
    setup.map_left = math::Fixed::from_raw(fields.map_left);
    setup.map_right = math::Fixed::from_raw(fields.map_right);
    setup.map_top = math::Fixed::from_raw(fields.map_top);
    setup.map_width = fields.map_width;
    setup.side_limit = fields.side_limit;
    setup.rain_height = fields.rain_height;
    setup.loose_worm_order = fields.loose_worm_order;
    setup.standings_weigh_health = fields.standings_weigh_health;
    setup.announce_events = fields.announce_events;
    setup.plural_speech = fields.plural_speech;
    setup.plain_team_names = fields.plain_team_names;
    setup.pickups_after_damage = fields.pickups_after_damage;
    setup.select_worm_super = fields.select_worm_super;
    setup.control_rules = fields.control_rules;
    setup.participant_builds_57_to_72 = fields.participant_builds_57_to_72;
    setup.participant_below_build_583 = fields.participant_below_build_583;
    setup.no_checksum_resync = fields.no_checksum_resync;
    setup.checksum_glyph_mode = fields.checksum_glyph_mode;
    setup.step_notifies_turn = fields.step_notifies_turn;
    setup.checks_command_sizes = fields.checks_command_sizes;
    setup.withholds_a_sheep = fields.withholds_a_sheep;
    setup.mirrored_scatter = fields.mirrored_scatter;
    setup.team_state_rule = fields.team_state_rule;
    setup.cluster_drop_keeps_countdown = fields.cluster_drop_keeps_countdown;
    setup.message_set = fields.message_set;
    setup.snapshot_rule = fields.snapshot_rule;
    setup.snapshot_layout = fields.snapshot_layout;
    setup.checksum_log_count = fields.checksum_log_count;
    setup.has_display = fields.has_display != 0;
    setup.sheep_copy = fields.sheep_copy;
}

}  // namespace wh::sim
