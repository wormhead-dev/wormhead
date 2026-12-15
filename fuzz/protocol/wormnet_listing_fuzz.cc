// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::Listing. The input is a script of
// events (start, tick, HTTP answer/failure, IRC connect/receive/failure, match
// started, lobby left, time passing), answers and local addresses taken from
// the script. Checks: no crash or sanitizer report, every HTTP request a well
// formed Login.asp, RequestChannelScheme.asp or Game.asp request, at most one
// HTTP request waiting at a time, well-paired IRC connect/send/close, a listed
// game without an error, and ids within WA.exe's 40 bytes.
#include <wh/protocol/wormnet/listing.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <variant>

namespace wormnet = wh::protocol::wormnet;
namespace http = wormnet::http;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

struct State {
    std::size_t waiting = 0;
    bool on_irc = false;
};

// The requests made, each HTTP answered before the next and IRC balanced.
State check(wormnet::Listing& listing, State state) {
    for (const wormnet::BrowseRequest& request : listing.take_requests()) {
        if (const auto* get = std::get_if<wormnet::HttpGet>(&request)) {
            require(get->request.starts_with("GET Http://"));
            require(get->request.ends_with("\r\n\r\n"));
            for (const std::string_view prefix : {"\r\nUserLevel: ", "\r\nUserServerIdent: "}) {
                if (const std::size_t at = get->request.find(prefix); at != std::string::npos) {
                    const std::size_t start = at + prefix.size();
                    const std::size_t end = get->request.find("\r\n", start);
                    require(end != std::string::npos);
                    require(end - start < http::ID_CAPACITY);
                    for (std::size_t pos = start; pos < end; ++pos) {
                        require(static_cast<std::uint8_t>(get->request[pos]) >= 0x20);
                    }
                }
            }
            require(get->request.contains("/wormageddonweb/Login.asp?") ||
                    get->request.contains("/wormageddonweb/RequestChannelScheme.asp?") ||
                    get->request.contains("/wormageddonweb/Game.asp?Cmd="));
            ++state.waiting;
        } else if (std::holds_alternative<wormnet::IrcConnect>(request)) {
            require(!state.on_irc);
            state.on_irc = true;
        } else if (const auto* send = std::get_if<wormnet::IrcSend>(&request)) {
            require(state.on_irc);
            require(send->bytes.ends_with("\r\n"));
        } else {
            require(state.on_irc);
            state.on_irc = false;
        }
    }

    require(state.waiting <= 1);
    require(listing.step() != wormnet::ListingStep::LISTED || listing.error() == wormnet::ListingError::NONE);
    require(listing.game_id().size() < http::ID_CAPACITY);
    require(listing.user_id().size() < http::ID_CAPACITY);
    return state;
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
    State state;

    for (std::size_t at = 0; at < script.size();) {
        const std::uint8_t op = script[at++];
        const std::size_t wanted = at < script.size() ? script[at++] : 0;
        const std::span<const std::uint8_t> bytes = script.subspan(at, std::min(wanted, script.size() - at));

        switch (op % 10) {
        case 0:
            listing.start(now);
            break;
        case 1:
            listing.tick(now);
            break;
        case 2:
            if (state.waiting > 0) {
                // The answer, from the loopback address when the op's top bit is set.
                const std::string address = (op & 0x80) != 0 ? "127.0.0.1" : "192.168.1.10";
                listing.http_answered(bytes, address, now);
                --state.waiting;
            }

            at += bytes.size();
            break;
        case 3:
            if (state.waiting > 0) {
                listing.http_failed(now);
                --state.waiting;
            }

            break;
        case 4:
            if (state.on_irc) {
                listing.irc_connected();
            }

            break;
        case 5:
            if (state.on_irc) {
                listing.irc_received(bytes, now);
            }

            at += bytes.size();
            break;
        case 6:
            if (state.on_irc) {
                listing.irc_failed(now);
            }

            break;
        case 7:
            listing.close_game();
            break;
        case 8:
            listing.leave();
            break;
        default:
            now += static_cast<std::int64_t>(wanted) * 1000;
            break;
        }

        state = check(listing, state);
    }

    return 0;
}
