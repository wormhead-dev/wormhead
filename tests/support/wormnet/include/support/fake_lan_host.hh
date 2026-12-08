// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/udp_socket.hh>
#include <wh/protocol/lan/discovery.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <utility>

namespace wh::test {

// A game hosted on this machine, which answers the local network's query
// with its record as a WA host does.
class FakeLanHost {
public:
    explicit FakeLanHost(protocol::lan::Game&& hosted) : game(std::move(hosted)), socket_(opened()) {}

    protocol::lan::Game game;
    bool answering = true;
    // Sends bytes that are no record before each answer.
    bool noisy = false;
    // How many games it answers a query with, on the ports from its game's
    // port up.
    int games = 1;
    int queries = 0;

    // Where it takes the queries.
    [[nodiscard]] network::Endpoint at() const {
        const std::optional<network::Endpoint> local = socket_.local_endpoint();
        REQUIRE(local.has_value());
        return local.value();
    }

    void update() {
        while (const std::optional<network::Datagram> datagram = socket_.receive()) {
            if (!std::ranges::equal(datagram->bytes, protocol::lan::query())) {
                continue;
            }
            ++queries;
            if (answering && noisy) {
                REQUIRE(socket_.send(datagram->from, protocol::lan::query()));
            }
            for (int answer = 0; answering && answer < games; ++answer) {
                protocol::lan::Game hosted = game;
                hosted.port = static_cast<std::uint16_t>(game.port + answer);
                REQUIRE(socket_.send(datagram->from, protocol::lan::game_answer(hosted)));
            }
        }
    }

private:
    static network::UdpSocket opened() {
        auto socket = network::UdpSocket::open({.address = network::LOOPBACK});
        REQUIRE(socket.has_value());
        return std::move(socket).value();
    }

    network::UdpSocket socket_;
};

}  // namespace wh::test
