// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::Browser. The input is a script of
// events (refresh, tick, an HTTP answer or failure, an IRC connection, bytes
// or failure, time passing), answers and IRC bytes taken from the script.
// Checks: no crash or sanitizer report, every request well formed, a round
// running has no error, every channel named and every listed game's id
// non-zero.
#include <wh/protocol/wormnet/browse.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <variant>

namespace wormnet = wh::protocol::wormnet;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check(wormnet::Browser& browser) {
    for (const auto& request : browser.take_requests()) {
        if (const auto* get = std::get_if<wormnet::HttpGet>(&request)) {
            require(get->request.starts_with("GET Http://"));
            require(get->request.ends_with("\r\n\r\n"));
        } else if (const auto* connect = std::get_if<wormnet::IrcConnect>(&request)) {
            require(!connect->host.empty());
            require(connect->port != 0);
        } else if (const auto* send = std::get_if<wormnet::IrcSend>(&request)) {
            require(send->bytes.ends_with("\r\n"));
        }
    }

    require(!browser.busy() || browser.error() == wormnet::BrowseError::NONE);

    for (const auto& channel : browser.channels()) {
        require(!channel.channel.name.empty());
        require(std::ranges::none_of(channel.games, [](const auto& game) { return game.id == 0; }));
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    wormnet::Browser browser(wormnet::BrowseOptions{});
    std::int64_t now = 0;

    for (std::size_t at = 0; at < script.size();) {
        const std::uint8_t op = script[at++];
        const std::size_t wanted = at < script.size() ? script[at++] : 0;
        const std::span<const std::uint8_t> bytes = script.subspan(at, std::min(wanted, script.size() - at));

        switch (op % 8) {
        case 0:
            browser.refresh(now);
            break;
        case 1:
            browser.tick(now);
            break;
        case 2:
            browser.http_answered(bytes, now);
            at += bytes.size();
            break;
        case 3:
            browser.http_failed(now);
            break;
        case 4:
            browser.irc_connected();
            break;
        case 5:
            browser.irc_received(bytes, now);
            at += bytes.size();
            break;
        case 6:
            browser.irc_failed(now);
            break;
        default:
            now += static_cast<std::int64_t>(wanted) * 1000;
            break;
        }

        check(browser);
    }

    return 0;
}
