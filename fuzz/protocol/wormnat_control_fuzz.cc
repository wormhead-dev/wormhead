// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnat::Control. The input is the control
// connection's bytes, cut into chunks whose lengths the script gives, read
// once whole and once in chunks. Checks: no crash or sanitizer report, both
// readings alike, a game's port only while open and never 0 or 0xFFFF, no
// player's port 0, and no more players than words read.
#include <wh/protocol/wormnat/control.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace wormnat = wh::protocol::wormnat;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

std::vector<std::uint16_t> players_of(wormnat::Control& control) {
    std::vector<std::uint16_t> players;

    while (const auto port = control.take_player()) {
        require(*port != 0);
        players.push_back(*port);
    }

    return players;
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    if (script.empty()) {
        return 0;
    }

    // The first byte's low bits are the chunks' length; the rest is the link.
    const std::size_t chunk = (script[0] & 0x07U) + 1U;
    const std::span<const std::uint8_t> link = script.subspan(1);

    wormnat::Control whole;
    whole.received(link);

    wormnat::Control chunked;
    std::vector<std::uint16_t> chunked_players;

    for (std::size_t at = 0; at < link.size(); at += chunk) {
        chunked.received(link.subspan(at, std::min(chunk, link.size() - at)));
        require(chunked.game_port().has_value() == (chunked.step() == wormnat::ControlStep::OPEN));

        for (const std::uint16_t port : players_of(chunked)) {
            chunked_players.push_back(port);
        }
    }

    require(whole.step() == chunked.step());
    require(whole.game_port() == chunked.game_port());
    require(players_of(whole) == chunked_players);
    require(chunked_players.size() <= link.size() / 2);

    if (const auto port = whole.game_port()) {
        require(*port != 0 && *port != 0xFFFF);
        require(wormnat::advertised_address(wormnat::PROXY_HOST, *port).starts_with("proxy.wormnet.net:"));
    }

    return 0;
}
