// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's block queue: the push, and the pops the frame flush and the drain
// do.
#include <wh/protocol/session/block_queue.hh>

#include <optional>

namespace wh::protocol::session {

namespace {

std::optional<std::size_t> fit_offset(std::size_t write, std::size_t read, std::size_t capacity, std::size_t taken) {
    if (write >= read) {
        if (write + taken < capacity) {
            return write;
        }

        return taken < read ? std::optional<std::size_t>{std::size_t{0}} : std::nullopt;
    }

    return write + taken < read ? std::optional<std::size_t>{write} : std::nullopt;
}

}  // namespace

bool BlockQueue::fits(std::size_t size) const { return fit_offset(write_, read_, capacity_, stride(size)).has_value(); }

bool BlockQueue::push(std::span<const std::uint8_t> bytes) {
    const std::size_t taken = stride(bytes.size());
    const std::optional<std::size_t> offset = fit_offset(write_, read_, capacity_, taken);
    if (!offset) {
        return false;
    }

    blocks_.push_back({.offset = *offset, .bytes = {bytes.begin(), bytes.end()}});
    write_ = *offset + taken;
    return true;
}

// The frame flush's pop
void BlockQueue::pop() {
    blocks_.pop_front();

    if (blocks_.empty()) {
        write_ = 0;
        read_ = 0;
    } else {
        read_ = blocks_.front().offset;
    }
}

std::size_t BlockQueue::used() const {
    if (write_ < read_) {
        return capacity_ - read_ + write_;
    }

    return write_ - read_;
}

// The fill, as the session's flow control reads it
std::int32_t BlockQueue::fill() const { return static_cast<std::int32_t>(used() * 100 / capacity_); }

}  // namespace wh::protocol::session
