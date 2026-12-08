// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <native_sockets.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::wormnet::test {

// A server on this machine that answers a connection with its page as soon
// as the connection comes, reads nothing, and a few updates later drops it:
// the system breaks a connection closed with bytes unread, where a server
// that read its request would close it.
class BreakingServer {
public:
    explicit BreakingServer(std::string&& page) : page_(std::move(page)), listener_(listening()) {}

    [[nodiscard]] std::uint16_t port() const {
        const std::optional<network::Endpoint> local = network::native::local_endpoint(listener_.handle());
        REQUIRE(local.has_value());
        return local.value().port;
    }

    void update() {
        // Dropped only once its visitor had the updates to send the request
        // and to read the page.
        for (Visitor& visitor : visitors_) {
            --visitor.updates_left;
        }
        std::erase_if(visitors_, [](const Visitor& visitor) { return visitor.updates_left <= 0; });

        for (network::Socket visitor(network::native::accept(listener_.handle())); visitor.open();
             visitor = network::Socket(network::native::accept(listener_.handle()))) {
            std::vector<std::uint8_t> bytes(page_.size());
            std::ranges::transform(page_, bytes.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
            const network::native::Transfer sent = network::native::send(visitor.handle(), bytes);
            REQUIRE(sent.outcome == network::native::Outcome::DONE);
            REQUIRE(sent.bytes == bytes.size());
            visitors_.push_back({.socket = std::move(visitor), .updates_left = UPDATES_KEPT});
        }
    }

private:
    static constexpr int UPDATES_KEPT = 8;

    struct Visitor {
        network::Socket socket;
        int updates_left = 0;
    };

    static network::Socket listening() {
        network::Socket listener(network::native::open(network::native::Protocol::TCP));
        REQUIRE(listener.open());
        REQUIRE(network::native::bind(listener.handle(), {.address = network::LOOPBACK}));
        REQUIRE(network::native::listen(listener.handle()));
        return listener;
    }

    std::string page_;
    network::Socket listener_;
    std::vector<Visitor> visitors_;
};

}  // namespace wh::wormnet::test
