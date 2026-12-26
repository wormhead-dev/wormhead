// SPDX-License-Identifier: GPL-3.0-or-later
// Converts between wh::controls::ActionLog (held-action frames) and
// wh::protocol::session::RoundPayload (the wire representation carried by
// RoundExchange).
#pragma once

#include <wh/controls/commands/recorded_input.hh>
#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_messages.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::game {

[[nodiscard]] std::expected<protocol::session::RoundPayload, std::string> encode_round_input(
    std::uint32_t round, const RoundInput& input, std::size_t max_frames = protocol::session::ROUND_MAX_FRAMES);

[[nodiscard]] RoundInputs decode_round_inputs(const std::vector<protocol::session::VerifiedRoundPeer>& verified);

}  // namespace wh::game
