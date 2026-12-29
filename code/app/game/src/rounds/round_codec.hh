// SPDX-License-Identifier: GPL-3.0-or-later
// Converts between wh::controls::ActionLog (held-action frames) and
// wh::protocol::session::RoundPayload (the wire representation carried by
// RoundExchange).
#pragma once

#include <rounds/round_input.hh>

#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace wh::game {

[[nodiscard]] std::expected<protocol::session::RoundPayload, std::string> encode_round_input(
    std::uint32_t round, const RoundInput& input, std::size_t max_frames = protocol::session::ROUND_MAX_FRAMES);

[[nodiscard]] RoundInputs decode_round_inputs(const std::vector<protocol::session::VerifiedRoundPeer>& verified);

}  // namespace wh::game
