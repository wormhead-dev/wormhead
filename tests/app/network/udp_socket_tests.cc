// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/endpoint.hh>
#include <wh/network/udp_socket.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using wh::network::Datagram;
using wh::network::Endpoint;
using wh::network::UdpSocket;
using wh::test::until;

namespace {

// WA's question to the local network and the port it asks on; any bytes and
// any port would do.
constexpr std::array<std::uint8_t, 8> QUERY{8, 0, 0, 0, 0xD1, 0x07, 0, 0};
constexpr std::uint16_t QUERY_PORT = 17012;

std::vector<std::uint8_t> query() { return {QUERY.begin(), QUERY.end()}; }

// A socket on a port of the system's choosing, on this machine only.
struct Bound {
    UdpSocket socket;
    Endpoint at;
};

Bound bound() {
    auto socket = UdpSocket::open({.address = wh::network::LOOPBACK});
    REQUIRE(socket.has_value());
    const std::optional<Endpoint> at = socket.value().local_endpoint();
    REQUIRE(at.has_value());
    return {.socket = std::move(socket).value(), .at = at.value()};
}

// The next datagram `socket` gets.
Datagram next(UdpSocket& socket) {
    std::optional<Datagram> datagram;
    REQUIRE(until([&] {
        datagram = socket.receive();
        return datagram.has_value();
    }));
    return std::move(datagram).value();
}

}  // namespace

TEST_CASE("a datagram arrives whole, with where it came from", "[network]") {
    Bound asking = bound();
    Bound answering = bound();
    CHECK(asking.at.address == wh::network::LOOPBACK);
    CHECK(asking.at.port != answering.at.port);
    CHECK_FALSE(answering.socket.receive().has_value());

    REQUIRE(asking.socket.send(answering.at, QUERY));
    CHECK(next(answering.socket) == Datagram{.from = asking.at, .bytes = query()});

    const std::vector<std::uint8_t> answer(188, 0x5A);
    REQUIRE(answering.socket.send(asking.at, answer));
    CHECK(next(asking.socket) == Datagram{.from = answering.at, .bytes = answer});
}

TEST_CASE("datagrams are read one at a time, in the order they came", "[network]") {
    Bound sending = bound();
    Bound reading = bound();

    REQUIRE(sending.socket.send(reading.at, std::vector<std::uint8_t>{1}));
    REQUIRE(sending.socket.send(reading.at, std::vector<std::uint8_t>{}));
    REQUIRE(sending.socket.send(reading.at, std::vector<std::uint8_t>{3, 3, 3}));

    CHECK(next(reading.socket).bytes == std::vector<std::uint8_t>{1});
    CHECK(next(reading.socket).bytes.empty());
    CHECK(next(reading.socket).bytes == std::vector<std::uint8_t>{3, 3, 3});
    CHECK_FALSE(reading.socket.receive().has_value());
}

TEST_CASE("a datagram longer than the longest kept is dropped", "[network]") {
    Bound sending = bound();
    Bound reading = bound();

    REQUIRE(sending.socket.send(reading.at, std::vector<std::uint8_t>(wh::network::MAX_DATAGRAM_SIZE + 1, 0xEE)));
    const std::vector<std::uint8_t> longest(wh::network::MAX_DATAGRAM_SIZE, 0x11);
    REQUIRE(sending.socket.send(reading.at, longest));

    CHECK(next(reading.socket).bytes == longest);
    CHECK_FALSE(reading.socket.receive().has_value());
}

TEST_CASE("a datagram nobody took does not stop the ones behind it", "[network]") {
    Bound reading = bound();
    Bound sending = bound();
    Endpoint nobody;
    {
        // The port is free again once its socket is gone.
        const Bound gone = bound();
        nobody = gone.at;
    }

    // Where the system tells of the first datagram's refusal, it tells the
    // socket that sent it, on its next read.
    REQUIRE(reading.socket.send(nobody, QUERY));
    REQUIRE(sending.socket.send(reading.at, QUERY));
    CHECK(next(reading.socket) == Datagram{.from = sending.at, .bytes = query()});
}

TEST_CASE("a socket sends to everyone only once it is allowed to", "[network]") {
    Bound bound_here = bound();
    const Endpoint everyone{.address = wh::network::BROADCAST, .port = QUERY_PORT};

    CHECK_FALSE(bound_here.socket.send(everyone, QUERY));
    CHECK(bound_here.socket.allow_broadcast());
}

TEST_CASE("a port a socket holds takes no second socket", "[network]") {
    const Bound first = bound();

    const auto second = UdpSocket::open(first.at);
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error() == wh::network::OpenError::NOT_BOUND);
}
