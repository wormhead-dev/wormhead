// SPDX-License-Identifier: GPL-3.0-or-later
// What the engine's frames over a network read of a peer's queue
// (network_frame.cpp, realtime_frame.cpp).
#pragma once

#include <wh/match_engine/network.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

// A command of a peer's queue, its size the block's less its id.
[[nodiscard]] sim::Command command_of(std::span<const std::uint8_t> block);

// A realtime part's timing, for time sync: the frame the sender's match was
// at when the part went out, and the sender's lead over each peer as it
// measures it (RealtimeLink::lead), in quarters of a frame, NO_LEAD for none.
inline constexpr std::int8_t NO_LEAD = std::numeric_limits<std::int8_t>::min();

struct PartTiming {
    std::uint32_t sent_at = 0;
    std::array<std::int8_t, NETWORK_PEERS> leads{};
};

// What a realtime part's header says (network.h, REALTIME_PART): the rule's
// turn the part belongs to, the check it carries, and its timing (none in a
// header too short for it).
struct PartHeader {
    std::uint32_t turn = 0;
    std::optional<RealtimeCheck> check;
    std::optional<PartTiming> timing;
};

// The command as a part's header, in a match under the realtime rule; none
// for any other command, and in any other match.
[[nodiscard]] std::optional<PartHeader> part_header(const sim::MatchState& match, const sim::Command& command);

// What a hidden move's blob says (network.h, HIDDEN_COMMIT to
// HIDDEN_VERDICT): its kind, the move's frame, and its bytes after them.
struct HiddenBlob {
    std::uint8_t kind = 0;
    std::uint32_t turn = 0;
    std::vector<std::uint8_t> bytes;
};

// The command as a hidden move's blob, in a match under the realtime rule;
// none for any other command, a blob too short for its kind, and in any
// other match.
[[nodiscard]] std::optional<HiddenBlob> hidden_blob(const sim::MatchState& match, const sim::Command& command);

}  // namespace wh::match_engine
