// SPDX-License-Identifier: GPL-3.0-or-later
// The setup fields a recording carries: the run of WA.exe's match data the
// setup's plain fields come from (the map's bounds and width, its border, the
// rules that follow the oldest peer, the display). Each named field is read
// into the MatchSetup field of the same name.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/match_setup.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

struct SetupFields {
    std::int32_t weapon_rules_version{};
    std::int32_t local_player{};
    std::array<std::uint8_t, 0x98> unused_1{};
    // The worm placement's generator before the match's first step.
    std::uint32_t placement_random{};
    std::array<std::uint8_t, 0x7C> unused_2{};
    PlacementRule worm_placement{};
    std::array<std::uint8_t, 0x154> unused_3{};
    std::array<std::uint8_t, SHEEP_COPY_SIZE> sheep_copy{};
    std::array<std::uint8_t, 0x13C> unused_4{};
    std::uint32_t has_border{};
    std::uint32_t water_bottom_percent{};
    std::array<std::uint8_t, 0x18> unused_5{};
    std::int32_t map_left{};  // 16.16
    std::int32_t map_right{};
    std::int32_t map_top{};
    std::array<std::uint8_t, 0x18> unused_6{};
    std::int32_t map_width{};
    std::int32_t map_height{};
    std::array<std::uint8_t, 4> unused_7{};
    std::int32_t side_limit{};
    std::int32_t rain_height{};
    std::array<std::uint8_t, 0x63E> unused_8{};
    decltype(MatchSetup::participant_builds_57_to_72) participant_builds_57_to_72{};
    std::uint8_t no_checksum_resync{};
    ChecksumGlyphs checksum_glyph_mode{};
    std::uint8_t loose_worm_order{};
    std::uint8_t standings_weigh_health{};
    std::uint8_t step_notifies_turn{};
    std::uint8_t checks_command_sizes{};
    std::uint8_t withholds_a_sheep{};
    std::uint8_t announce_events{};
    std::uint8_t plural_speech{};
    std::uint8_t mirrored_scatter{};
    std::uint8_t team_state_rule{};
    std::uint8_t cluster_drop_keeps_countdown{};
    std::uint8_t plain_team_names{};
    std::uint8_t message_set{};
    std::uint8_t pickups_after_damage{};
    std::array<std::uint8_t, 2> unused_9{};
    decltype(MatchSetup::participant_below_build_583) participant_below_build_583{};
    std::uint8_t snapshot_rule{};
    std::uint8_t snapshot_layout{};
    std::uint8_t select_worm_super{};
    std::uint8_t control_rules{};
    std::array<std::uint8_t, 3> unused_10{};
    std::int32_t checksum_log_count{};
    std::array<std::uint8_t, 0xB0> unused_11{};
    std::uint32_t has_display{};
    std::array<std::uint8_t, 4> unused_12{};
};

static_assert(sizeof(SetupFields) == 0xCB0);
static_assert(StreamBlock<SetupFields>);
static_assert(offsetof(SetupFields, placement_random) == 0xA0 && offsetof(SetupFields, worm_placement) == 0x120 &&
              offsetof(SetupFields, sheep_copy) == 0x278 && offsetof(SetupFields, has_border) == 0x52C &&
              offsetof(SetupFields, map_left) == 0x54C && offsetof(SetupFields, map_width) == 0x570 &&
              offsetof(SetupFields, side_limit) == 0x57C &&
              offsetof(SetupFields, participant_builds_57_to_72) == 0xBC2 &&
              offsetof(SetupFields, no_checksum_resync) == 0xBCF &&
              offsetof(SetupFields, participant_below_build_583) == 0xBE0 &&
              offsetof(SetupFields, snapshot_rule) == 0xBED && offsetof(SetupFields, checksum_log_count) == 0xBF4 &&
              offsetof(SetupFields, has_display) == 0xCA8);

// The fields from the first sizeof(SetupFields) of `bytes`, which holds at
// least that many.
[[nodiscard]] SetupFields setup_fields_of(std::span<const std::uint8_t> bytes);

}  // namespace wh::sim
