// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::request_from_header -- what WA.exe reads from a replay's
// header chunk, as the match request the setup takes (docs/design/setup.md,
// section 4.9). Field copies, and the active scheme as WA.exe assembles it
// (wh::assets::scheme_from_replay). A recording of WORMHEAD's own format
// brings the match's WORMHEAD rules with it.
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <cstdint>
#include <expected>

namespace wh::match_setup {

// Stops on a mission (header kinds 2 and 3) and below header format 3,
// where the built-in scheme index is whatever the process held before.
// A built-in scheme is read from `builtins`, the player's game's. The map
// descriptor is the caller's to add. With WORMHEAD's part the match gets its
// WORMHEAD rules and whether it was over a network from there. A part of a
// later version of WORMHEAD stops, and so do rules that change nothing, that
// don't read or that this build doesn't play, rather than the match being
// played by other rules than its own.
[[nodiscard]] std::expected<sim::setup::MatchRequest, sim::setup::SetupStop> request_from_header(
    const protocol::wagame::Header& header, const sim::setup::HostSwitches& host,
    const assets::BuiltinSchemes& builtins);

// The build stamp 3.8.1 writes: key 0xEF5B5835 and its own PE time stamp
// rounded down to a multiple of 3, plus the edition byte (1), xor 0x2CA69815.
inline constexpr protocol::wagame::BuildStamp BUILD_STAMP_3_8_1{.key = 0xEF5B5835, .exe_stamp = 0x730EC85E};

// The other way: the header chunk WA.exe writes when a match set up from
// `request` starts recording, at `creation_time` (time_t, low 32 bits). It is
// container and header format 20 with one time record, kind 1 and the scheme
// cut as WA.exe cuts it for a replay; network peers mark it online. A match
// with WORMHEAD rules has WORMHEAD's part: this build's logic version, whether
// it is or was over a network, and the rules. Of the rest of the
// request it reads only what WA.exe writes; the alliance order is written as
// the request holds it (for mode 0xFFFF the draw WA.exe makes first is the
// caller's), and a stocked alliance's marker is 1. Below logic version 10 the
// names must be raw, from 10 counted, as write_header takes them.
[[nodiscard]] protocol::wagame::Header header_from_request(
    const sim::setup::MatchRequest& request, std::uint32_t creation_time,
    const protocol::wagame::BuildStamp& build_stamp = BUILD_STAMP_3_8_1);

}  // namespace wh::match_setup
