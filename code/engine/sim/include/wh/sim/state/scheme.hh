// SPDX-License-Identifier: GPL-3.0-or-later
// The match settings and setup as WA.exe keeps them, read into wh-sim's
// types: the match settings block (the match settings, the scheme
// expanded at match start) and a recording's setup fields. A host hands wh-sim
// these bytes, laid out as the sync stream and the recording hold them.
#pragma once

#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/settings.hh>

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

// The bytes of the match settings block wh-sim reads, from its start.
inline constexpr std::size_t SCHEME_SIZE = 0xDC00;

// The settings in a match settings block of at least SCHEME_SIZE bytes.
[[nodiscard]] Settings settings_from_scheme(std::span<const std::uint8_t> scheme);

// Sets the setup's plain fields (the map's bounds and width, its border, the
// rules that follow the oldest peer, the display) from a recording's setup
// fields, at least sizeof(SetupFields) bytes (setup_fields.hh). The game
// data (sprites, shapes, weapons) are left as they are.
void read_setup_fields(MatchSetup& setup, std::span<const std::uint8_t> field_bytes);

}  // namespace wh::sim
