// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace wh::network {

// A host's IPv4 addresses, looked up on a thread of its own. The system
// gives no way to stop a lookup, and one takes as long as the network is
// slow, so nothing ever waits for that thread: a lookup dropped before its
// answer came ends by itself, and the app ends without it. A name that is
// an address, "192.0.2.7", is its own answer, with no network asked. A copy
// shares the lookup and its answer.
class NameLookup {
public:
    explicit NameLookup(std::string&& host);

    [[nodiscard]] bool done() const { return answer_->done.load(std::memory_order_acquire); }

    // None when the name is unknown or empty. Read once it is done.
    [[nodiscard]] const std::vector<std::uint32_t>& addresses() const { return answer_->addresses; }

private:
    // The thread's and the lookup's: whichever lasts longer keeps it.
    struct Answer {
        std::vector<std::uint32_t> addresses;
        std::atomic<bool> done = false;
    };

    std::shared_ptr<Answer> answer_;
};

}  // namespace wh::network
