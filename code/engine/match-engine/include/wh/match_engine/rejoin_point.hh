// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine -- a RejoinPoint (network.h) as the host sends it to a player
// who rejoins a battle royale game (docs/plans/realtime.md BR6b): WORMHEAD's
// own bytes, which no WA.exe sends or reads.
//
// Numbers are LEB128 varints, the signed ones zigzagged: "WHRJ" and the
// form (1); the session's sequences and statuses; the presence, field by
// field; the realtime link's players, turn and quits and its checks; the
// move (its frame, players, refused and sitting, then each player's script
// as hidden_script.h's bytes, commit and reveal); then the steps. Each step
// is a tag: INPUT, its keys follow; COMMANDS, its commands follow (each its
// id, size and payload words); REPEAT and a count, the step before taken
// that many times more. A tag with neither INPUT nor COMMANDS is the step
// before once more. The first step's step before is an empty one with the
// default keys.
#pragma once

#include <wh/match_engine/network.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

// The most steps a point holds: three hours' frames, past any match's (a
// host that kept more gives a point no machine reads).
inline constexpr std::size_t MOST_KEPT_STEPS = std::size_t{50} * 60 * 60 * 3;
// The most commands of a step, and words of a command's payload.
inline constexpr std::size_t MOST_STEP_COMMANDS = 4096;
inline constexpr std::size_t MOST_PAYLOAD_WORDS = 1024;

[[nodiscard]] std::vector<std::uint8_t> rejoin_point_bytes(const RejoinPoint& point);

// The point the bytes hold; none for bytes cut short, with bytes left over,
// past a limit above, of another form, or with a session status, script or
// count out of its range.
[[nodiscard]] std::optional<RejoinPoint> rejoin_point_of(std::span<const std::uint8_t> bytes);

}  // namespace wh::match_engine
