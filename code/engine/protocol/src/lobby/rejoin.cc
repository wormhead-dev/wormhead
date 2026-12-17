// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's own (docs/plans/realtime.md BR6b): no WA.exe function.
#include <wh/protocol/lobby/rejoin.hh>

#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

namespace wh::protocol::lobby {

namespace {

void append(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> message) {
    const std::vector<std::uint8_t> framed = framing::frame(framing::Channel::LOBBY, message);
    out.insert(out.end(), framed.begin(), framed.end());
}

void append_replies(std::vector<std::uint8_t>& out, framing::Receiver& stream) {
    for (const std::vector<std::uint8_t>& reply : stream.take_replies()) {
        out.insert(out.end(), reply.begin(), reply.end());
    }
}

}  // namespace

void RejoinDoor::received(std::span<const std::uint8_t> bytes) {
    if (state_ == DoorState::REFUSED) {
        return;
    }

    stream_.push(bytes);
    read();
}

void RejoinDoor::read() {
    while (state_ == DoorState::KNOCKING) {
        const auto message = stream_.receive(MAX_MESSAGE_SIZE);
        append_replies(outgoing_, stream_);

        if (!message) {
            if (message.error() == framing::ReceiveError::NO_MESSAGE) {
                return;
            }

            continue;
        }

        const auto seat = read_wormhead_rejoin(*message);
        if (opcode_of(*message) == Opcode::WORMHEAD_REJOIN && seat && seat->row >= 0 &&
            static_cast<std::size_t>(seat->row) < PLAYER_ROWS &&
            seats_.at(static_cast<std::size_t>(seat->row)) == seat->token) {
            state_ = DoorState::TAKEN;
            row_ = static_cast<std::size_t>(seat->row);
        } else {
            refuse();
        }
    }
}

void RejoinDoor::pass() {
    if (state_ == DoorState::KNOCKING && ++passes_ >= REJOIN_PASSES) {
        refuse();
    }
}

void RejoinDoor::refuse() {
    if (state_ != DoorState::REFUSED) {
        append(outgoing_, bare(Opcode::GAME_CLOSED));
        state_ = DoorState::REFUSED;
    }
}

std::vector<std::uint8_t> RejoinDoor::take_outgoing() { return std::exchange(outgoing_, {}); }

framing::Receiver RejoinDoor::take_stream() {
    return std::exchange(stream_, framing::Receiver(framing::Channel::LOBBY));
}

std::vector<std::uint8_t> point_pieces(std::span<const std::uint8_t> point) {
    std::vector<std::uint8_t> out;
    if (point.size() > MOST_POINT_BYTES) {
        return out;
    }

    std::size_t offset = 0;

    do {
        const std::span<const std::uint8_t> piece =
            point.subspan(offset, std::min(POINT_PIECE_SIZE, point.size() - offset));
        append(out, wormhead_point({.total = static_cast<std::uint32_t>(point.size()),
                                    .offset = static_cast<std::uint32_t>(offset),
                                    .bytes = {piece.begin(), piece.end()}}));
        offset += piece.size();
    } while (offset < point.size());

    return out;
}

RejoinCall::RejoinCall(const Seat& seat) { append(outgoing_, wormhead_rejoin(seat)); }

void RejoinCall::received(std::span<const std::uint8_t> bytes) {
    if (state_ != CallState::WAITING) {
        return;
    }

    stream_.push(bytes);
    read();
}

void RejoinCall::read() {
    while (state_ == CallState::WAITING) {
        const auto message = stream_.receive(MAX_MESSAGE_SIZE);
        append_replies(outgoing_, stream_);

        if (!message) {
            if (message.error() == framing::ReceiveError::NO_MESSAGE) {
                return;
            }

            continue;
        }

        if (opcode_of(*message) == Opcode::WORMHEAD_POINT) {
            take_piece(*message);
        } else {
            state_ = CallState::REFUSED;
        }
    }
}

void RejoinCall::take_piece(std::span<const std::uint8_t> message) {
    const auto piece = read_wormhead_point(message);
    if (!piece || (total_.has_value() && total_.value() != piece->total) || piece->offset != point_.size()) {
        state_ = CallState::REFUSED;
        return;
    }

    total_ = piece->total;
    point_.insert(point_.end(), piece->bytes.begin(), piece->bytes.end());

    if (point_.size() == piece->total) {
        state_ = CallState::POINT;
        stream_.set_channel(framing::Channel::GAME);
    }
}

void RejoinCall::connection_lost() {
    if (state_ == CallState::WAITING) {
        state_ = CallState::LOST;
    }
}

std::vector<std::uint8_t> RejoinCall::take_outgoing() { return std::exchange(outgoing_, {}); }

framing::Receiver RejoinCall::take_stream() {
    return std::exchange(stream_, framing::Receiver(framing::Channel::GAME));
}

}  // namespace wh::protocol::lobby
