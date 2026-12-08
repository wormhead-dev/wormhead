// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::framing. The input is a script of
// operations (push a chunk, switch channel, peek, receive with a capacity,
// take replies). Checks: no crash or sanitizer report, every delivered body
// fits the capacity it was received with, every reply is a 4-byte pong or
// wrong-channel notice, and messages are only kept while in the game.
#include <wh/protocol/framing.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>

namespace framing = wh::protocol::framing;
using framing::Channel;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    if (script.empty()) {
        return 0;
    }

    framing::Receiver receiver(static_cast<Channel>(script[0] % 6));

    for (std::size_t at = 1; at < script.size();) {
        const std::uint8_t op = script[at++];
        switch (op % 5) {
        case 0: {
            const std::size_t wanted = at < script.size() ? script[at++] % 64 : 0;
            const std::size_t count = std::min(wanted, script.size() - at);
            receiver.push(script.subspan(at, count));
            at += count;
            break;
        }
        case 1:
            receiver.set_channel(static_cast<Channel>((op >> 3) % 6));
            break;
        case 2: {
            const std::size_t kept = receiver.kept_count();
            const auto pending = receiver.pending_length();
            require(!pending || *pending >= framing::HEADER_SIZE);
            require(receiver.channel() == Channel::GAME || receiver.kept_count() == kept);
            break;
        }
        case 3: {
            const std::size_t capacity = static_cast<std::size_t>(op) * 2;
            const auto body = receiver.receive(capacity);
            require(!body || body->size() + framing::HEADER_SIZE <= capacity);
            break;
        }
        default:
            for (const auto& reply : receiver.take_replies()) {
                const auto channel = static_cast<Channel>(reply[0]);
                require(reply.size() == 4 && (channel == Channel::PONG || channel == Channel::WRONG_CHANNEL) &&
                        reply[2] == 4);
            }

            break;
        }
    }

    return 0;
}
