// SPDX-License-Identifier: GPL-3.0-or-later
// A match observer that folds every delivery into one count and one FNV-1a
// hash: the object, the message id, the sender, WA.exe's byte count and the
// payload's words up to its last nonzero one (so a message without words and a
// buffer of zeros read alike). Two runs that deliver the same messages to the
// same objects in the same order give the same trace.
#pragma once

#include <wh/sim/match_observer.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim::testing {

class DeliveryTrace final : public MatchObserver {
public:
    void delivered(ObjectId target, const Message& message) noexcept override {
        ++deliveries_;
        mix(target.value);
        mix(static_cast<std::uint32_t>(message.id));
        mix(message.sender.value);
        mix(static_cast<std::uint32_t>(message.size));
        std::size_t used = message.payload.size();
        while (used > 0 && message.payload[used - 1] == 0) {
            --used;
        }

        mix(static_cast<std::uint32_t>(used));

        for (const std::int32_t word : message.payload.first(used)) {
            mix(static_cast<std::uint32_t>(word));
        }
    }

    [[nodiscard]] std::uint64_t deliveries() const { return deliveries_; }

    [[nodiscard]] std::uint64_t hash() const { return hash_; }

private:
    void mix(std::uint32_t value) noexcept {
        for (int shift = 0; shift < 32; shift += 8) {
            hash_ ^= (value >> shift) & 0xFFu;
            hash_ *= 0x100000001B3u;
        }
    }

    std::uint64_t deliveries_ = 0;
    std::uint64_t hash_ = 0xCBF29CE484222325u;
};

}  // namespace wh::sim::testing
