// SPDX-License-Identifier: GPL-3.0-or-later
// Connection framing, as WA.exe's connections send, peek at, dispatch and
// receive messages, checked against a real WA.exe connection over loopback.
#include <wh/protocol/framing.hh>

#include <wh/protocol/bytes.hh>

#include <cassert>
#include <utility>

namespace wh::protocol::framing {

namespace {

std::size_t length_field(std::span<const std::uint8_t> message) {
    ByteReader reader(message.subspan(2, 2));
    return reader.u16();
}

std::vector<std::uint8_t> reply(Channel channel) { return frame(channel, {}); }

}  // namespace

std::vector<std::uint8_t> frame(Channel channel, std::span<const std::uint8_t> body) {
    std::vector<std::uint8_t> message(HEADER_SIZE + body.size());
    ByteWriter writer(message);
    writer.u8(static_cast<std::uint8_t>(channel));
    writer.u8(0);
    writer.u16(static_cast<std::uint16_t>(HEADER_SIZE + body.size()));
    writer.bytes(body);
    return message;
}

void Receiver::push(std::span<const std::uint8_t> bytes) { stream_.insert(stream_.end(), bytes.begin(), bytes.end()); }

void Receiver::drop(std::size_t count) {
    assert(count <= stream_.size());
    stream_.erase(stream_.begin(), stream_.begin() + static_cast<std::ptrdiff_t>(count));
}

bool Receiver::deliverable() {
    const auto channel = static_cast<Channel>(stream_[0]);
    if (channel == Channel::PING) {
        replies_.push_back(reply(Channel::PONG));
        return false;
    }

    if (channel == channel_) {
        return true;
    }

    if (channel == Channel::LOBBY && channel_ == Channel::GAME) {
        if (kept_.size() == KEPT_LOBBY_MESSAGES) {
            kept_.pop_front();
        }

        kept_.emplace_back(stream_.begin(), stream_.begin() + static_cast<std::ptrdiff_t>(length_field(stream_)));
    }

    if (channel == Channel::LOBBY || channel == Channel::GAME) {
        replies_.push_back(reply(Channel::WRONG_CHANNEL));
    }

    return false;
}

std::expected<std::size_t, ReceiveError> Receiver::pending_length() {
    if (channel_ == Channel::LOBBY && !kept_.empty()) {
        return length_field(kept_.front());
    }
    while (stream_.size() >= HEADER_SIZE) {
        const std::size_t length = length_field(stream_);
        if (length < HEADER_SIZE) {
            drop(HEADER_SIZE);
            continue;
        }

        if (stream_.size() < length) {
            break;
        }

        if (deliverable()) {
            return length;
        }

        drop(length);
    }

    return std::unexpected(ReceiveError::NO_MESSAGE);
}

std::expected<std::vector<std::uint8_t>, ReceiveError> Receiver::receive(std::size_t capacity) {
    dropped_prefix_size_ = 0;

    if (channel_ == Channel::LOBBY && !kept_.empty()) {
        const auto& message = kept_.front();
        const std::size_t length = length_field(message);
        if (capacity < length) {
            return std::unexpected(ReceiveError::TOO_LARGE);
        }

        std::vector<std::uint8_t> body(message.begin() + HEADER_SIZE,
                                       message.begin() + static_cast<std::ptrdiff_t>(length));
        kept_.pop_front();
        return body;
    }

    const auto pending = pending_length();
    if (!pending) {
        return std::unexpected(pending.error());
    }

    const std::size_t length = *pending;
    if (capacity < length) {
        if (length >= HEADER_SIZE + dropped_prefix_.size()) {
            dropped_prefix_ = {stream_[HEADER_SIZE], stream_[HEADER_SIZE + 1]};
            dropped_prefix_size_ = dropped_prefix_.size();
        }

        drop(length);
        return std::unexpected(ReceiveError::TOO_LARGE);
    }

    std::vector<std::uint8_t> body(stream_.begin() + HEADER_SIZE,
                                   stream_.begin() + static_cast<std::ptrdiff_t>(length));
    drop(length);
    return body;
}

std::vector<std::vector<std::uint8_t>> Receiver::take_replies() { return std::exchange(replies_, {}); }

}  // namespace wh::protocol::framing
