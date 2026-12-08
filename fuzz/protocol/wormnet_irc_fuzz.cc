// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::irc. The input is a connection's
// bytes, pushed in chunks whose sizes the first byte picks. Checks: no crash
// or sanitizer report, every line within WA.exe's 510 bytes and free of LF,
// every parsed message with a command, a numeric only for three digits, and
// a listed channel named.
#include <wh/protocol/wormnet/irc.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>

namespace irc = wh::protocol::wormnet::irc;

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

    const std::size_t chunk = std::size_t{1} + script[0];
    irc::LineReader reader;
    for (std::size_t at = 1; at < script.size(); at += chunk) {
        reader.push(script.subspan(at, std::min(chunk, script.size() - at)));

        for (auto line = reader.next(); line; line = reader.next()) {
            require(line->size() <= irc::MAX_LINE_SIZE);
            require(!line->contains('\n'));

            const auto message = irc::parse_message(*line);
            if (!message) {
                continue;
            }

            require(!message->command.empty());
            require(!message->numeric() || message->command.size() == 3);
            static_cast<void>(irc::pong_line(*message));

            if (const auto channel = irc::listed_channel(*message)) {
                require(!channel->name.empty());
                require(channel->users >= 0);
            }
        }
    }

    return 0;
}
