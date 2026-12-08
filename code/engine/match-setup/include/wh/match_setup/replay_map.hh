// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::map_request and land_source -- a replay's map descriptor
// (the container's map block) as WA.exe stores it and as its landscape
// generator builds from it.
//
// The descriptor's first dword is its kind. Above 0 the whole descriptor is a
// theme file (.thm) the replay reader writes to data\playback.thm; from 0 down
// the second dword is a seed, and kind -2 carries a map's name from offset 8,
// kinds -3 and -4 a map's number there.
#pragma once

#include <wh/assets/landgen/land_builder.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <cstdint>
#include <expected>
#include <span>

namespace wh::match_setup {

// What the replay reader stores in the settings block from the map
// descriptor. Stops
// on a descriptor too short for its kind and on a name of 33 bytes or more,
// which fails the replay reader.
[[nodiscard]] std::expected<sim::setup::MatchRequest::MapRequest, sim::setup::SetupStop> map_request(
    std::span<const std::uint8_t> descriptor);

// What the landscape generator builds from: the theme file, or for kind -1 a
// seeded map, whose rolling seed (the descriptor's seed) and logic version the
// caller fills in. Stops on a theme file that does not read, on the maps of
// the map library (kinds -2 to -4) and on the kinds the generator has no
// branch for.
[[nodiscard]] std::expected<assets::LandSource, sim::setup::SetupStop> land_source(
    std::span<const std::uint8_t> descriptor);

}  // namespace wh::match_setup
