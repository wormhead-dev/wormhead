// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lan's answer reader and a host's
// discovery socket. The input is a datagram, then read again as datagrams
// cut by its own bytes into a host's discovery socket. Checks: no crash or
// sanitizer report; a game read writes back an answer that reads as the same
// game; a query always asks for the record, whatever came before it.
#include <wh/protocol/lan/discovery.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>

namespace lan = wh::protocol::lan;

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
    const auto game = lan::read_game(std::span<const std::uint8_t>(data, size));
    if (game) {
        require(game->name.size() < lan::GAME_NAME_SIZE);
        require(game->host.size() < lan::HOST_NAME_SIZE);
        const auto again = lan::read_game(lan::game_answer(*game));
        require(again.has_value() && *again == *game);
    }

    const std::span<const std::uint8_t> input(data, size);
    lan::HostDiscovery discovery;
    for (std::size_t at = 0; at < input.size();) {
        const std::size_t length = std::min(std::size_t{input[at]} * 3U, input.size() - at - 1);
        static_cast<void>(discovery.asks_for_record(input.subspan(at + 1, length)));
        require(discovery.asks_for_record(lan::query()));
        at += length + 1;
    }

    return 0;
}
