// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/stream_link.hh>

#include <utility>

namespace wh::protocol::session {

StreamLink::StreamLink(framing::Receiver receiver) : receiver_(std::move(receiver)) {}

void StreamLink::push(std::span<const std::uint8_t> bytes) {
    if (!closed_) {
        receiver_.push(bytes);
    }
}

std::vector<std::uint8_t> StreamLink::take_outgoing() {
    take_replies();
    return std::exchange(outgoing_, {});
}

void StreamLink::lost(std::int32_t error) {
    if (error_ == 0) {
        error_ = error;
    }
}

framing::Receiver StreamLink::take_receiver() {
    take_replies();
    return std::exchange(receiver_, framing::Receiver(framing::Channel::LOBBY));
}

// The socket is up and the session has not closed it.
bool StreamLink::connected() const { return error_ == 0 && !closed_; }

std::int32_t StreamLink::send_backlog() const { return static_cast<std::int32_t>(outgoing_.size()) + unsent_; }

// The next message for the channel. One too large for `capacity` is dropped
// with no error of its own, so WA.exe reads what the stream's last recv left,
// 10035 once it is drained.
std::expected<std::vector<std::uint8_t>, std::int32_t> StreamLink::receive(std::size_t capacity) {
    if (closed_) {
        return std::unexpected(SOCKET_CLOSED);
    }

    auto message = receiver_.receive(capacity);
    take_replies();

    if (message) {
        return std::move(*message);
    }

    return std::unexpected(error_ != 0 ? error_ : SOCKET_WOULD_BLOCK);
}

// Framed on the stream's channel.
std::expected<void, std::int32_t> StreamLink::send(std::span<const std::uint8_t> body) {
    if (closed_) {
        return std::unexpected(SOCKET_CLOSED);
    }

    if (error_ != 0) {
        return std::unexpected(error_);
    }

    const std::vector<std::uint8_t> framed = framing::frame(receiver_.channel(), body);
    outgoing_.insert(outgoing_.end(), framed.begin(), framed.end());
    return {};
}

// The reason kept, then the connection closed.
std::int32_t StreamLink::close(LeaveReason reason) {
    closed_ = true;
    close_reason_ = reason;
    return 0;
}

void StreamLink::take_replies() {
    for (const auto& reply : receiver_.take_replies()) {
        outgoing_.insert(outgoing_.end(), reply.begin(), reply.end());
    }
}

}  // namespace wh::protocol::session
