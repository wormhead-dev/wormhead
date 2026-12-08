// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's block queue: the push, and the pops the frame flush and the drain
// do.
#include <wh/protocol/session/block_queue.hh>

namespace wh::protocol::session {

bool BlockQueue::push(std::span<const std::uint8_t> bytes) {
    const std::size_t taken = stride(bytes.size());
    std::size_t offset = write_;

    if (write_ >= read_) {
        if (write_ + taken >= capacity_) {
            offset = 0;

            if (taken >= read_) {
                return false;
            }
        }
    } else if (write_ + taken >= read_) {
        return false;
    }

    blocks_.push_back({.offset = offset, .bytes = {bytes.begin(), bytes.end()}});
    write_ = offset + taken;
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
