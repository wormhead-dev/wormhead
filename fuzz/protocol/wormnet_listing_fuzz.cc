// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::Listing. The input is a script of
// events (start, tick, an HTTP answer or failure, the match started, the
// lobby left, time passing), answers and local addresses taken from the
// script. Checks: no crash or sanitizer report, every request a well formed
// Game.asp or Login.asp request, at most one request waiting at a time, a
// listed game without an error, and ids within WA.exe's 40 bytes.
#include <wh/protocol/wormnet/listing.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <string>

namespace wormnet = wh::protocol::wormnet;
namespace http = wormnet::http;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

// The requests made, each answered before the next: how many await one.
std::size_t check(wormnet::Listing& listing, std::size_t waiting) {
    for (const wormnet::HttpGet& get : listing.take_requests()) {
        require(get.request.starts_with("GET Http://"));
        require(get.request.ends_with("\r\n\r\n"));
        require(get.request.contains("/wormageddonweb/Login.asp?") ||
                get.request.contains("/wormageddonweb/Game.asp?Cmd="));
        ++waiting;
    }

    require(waiting <= 1);
    require(listing.step() != wormnet::ListingStep::LISTED || listing.error() == wormnet::ListingError::NONE);
    require(listing.game_id().size() < http::ID_CAPACITY);
    require(listing.user_id().size() < http::ID_CAPACITY);
    return waiting;
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    wormnet::ListingOptions options;
    options.game.name = "game";
    options.game.nick = "Worm";
    options.game.channel = "#AnythingGoes";
    wormnet::Listing listing(options);
    std::int64_t now = 0;
    std::size_t waiting = 0;

    for (std::size_t at = 0; at < script.size();) {
        const std::uint8_t op = script[at++];
        const std::size_t wanted = at < script.size() ? script[at++] : 0;
        const std::span<const std::uint8_t> bytes = script.subspan(at, std::min(wanted, script.size() - at));

        switch (op % 7) {
        case 0:
            listing.start(now);
            break;
        case 1:
            listing.tick(now);
            break;
        case 2:
            if (waiting > 0) {
                // The answer, from the loopback address when the op's top bit is set.
                const std::string address = (op & 0x80) != 0 ? "127.0.0.1" : "192.168.1.10";
                listing.http_answered(bytes, address, now);
                --waiting;
            }

            at += bytes.size();
            break;
        case 3:
            if (waiting > 0) {
                listing.http_failed(now);
                --waiting;
            }

            break;
        case 4:
            listing.close_game();
            break;
        case 5:
            listing.leave();
            break;
        default:
            now += static_cast<std::int64_t>(wanted) * 1000;
            break;
        }

        waiting = check(listing, waiting);
    }

    return 0;
}
