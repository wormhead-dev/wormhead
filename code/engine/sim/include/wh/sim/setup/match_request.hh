// SPDX-License-Identifier: GPL-3.0-or-later
// What the front end has chosen when a match starts: the globals the
// recording's reader fills from a .WAgame and the host screen fills for a
// live match. Every pre-match function reads its part of it.
#pragma once

#include <wh/sim/setup/alliance_choice.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/player_choice.hh>
#include <wh/sim/setup/team_choice.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim::setup {

struct MatchRequest {
    // A time record pushed at the front of the participant history.
    struct HistoryEntry {
        std::uint32_t time = 0;
        std::uint8_t kind = 0;

        friend bool operator==(const HistoryEntry&, const HistoryEntry&) = default;
    };

    // The map descriptor as the worker stores it in the settings block
    // (from SettingsBlock::map_descriptor_kind to its map_name).
    struct MapRequest {
        MapKind descriptor_kind{};
        std::uint32_t seed = 0;
        std::int32_t number = 0;
        std::vector<std::uint8_t> name;

        friend bool operator==(const MapRequest&, const MapRequest&) = default;
    };

    std::int32_t logic_version = 0;     // SettingsBlock::logic_version
    std::uint16_t container_format = 0;  // SettingsBlock::container_format
    std::uint16_t header_format = 0;     // SettingsBlock::header_format
    std::int32_t build = -1;             // SettingsBlock::build; -1 below header format 16
    bool recorded_online = false;        // SettingsBlock::recorded_online
    std::uint8_t peers = 0;              // SettingsBlock::peers
    // SettingsBlock::plays_recording: the worker stores 1; false for a live
    // match.
    bool plays_recording = true;
    std::vector<HistoryEntry> history;  // in WA.exe's (front-pushed) order
    // The active scheme, as the worker leaves it.
    std::array<std::uint8_t, 402> scheme{};
    std::int8_t builtin_scheme = -1;  // the low byte of the scheme's number
    // The SCHEMES resource the alliances' weapon rows reads again for
    // a built-in scheme.
    std::vector<std::uint8_t> builtin_resource;
    std::uint8_t blood_default = 0;       // its low byte
    std::uint8_t rope_knock_default = 0;  // its low byte
    std::vector<std::uint8_t> local_name;
    std::uint8_t local_slot = 0;            // its low byte only
    std::array<std::optional<PlayerChoice>, 13> players{};
    std::array<std::optional<TeamChoice>, 6> teams{};
    AllianceChoice alliances;
    std::uint32_t rolling_seed = 0;  // as the header stores it
    MapRequest map;
    HostSwitches host;
    // The game's WORMHEAD rules, parsed and playable; none for a game WA.exe
    // could play.
    std::optional<WormheadRules> wormhead_rules;

    friend bool operator==(const MatchRequest&, const MatchRequest&) = default;
};

}  // namespace wh::sim::setup
