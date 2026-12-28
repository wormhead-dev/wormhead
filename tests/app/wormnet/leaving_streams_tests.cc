// SPDX-License-Identifier: GPL-3.0-or-later
// wh::wormnet::LeavingStreams: a closing connection goes once its last bytes
// are out, and one whose bytes the other side never takes goes when its time
// is up.
#include <leaving_streams.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using wh::network::Endpoint;
using wh::network::StreamState;
using wh::network::TcpListener;
using wh::network::TcpStream;
using wh::test::until;
using wh::wormnet::LEAVING_TIME_LIMIT;
using wh::wormnet::LeavingStreams;

namespace {

// What fill() queues at a time, and the most it queues: far more than any
// system holds for a connection nobody reads.
constexpr std::size_t FILL_CHUNK = std::size_t{1} * 1024 * 1024;
constexpr std::size_t MOST_FILLED = std::size_t{1} * 1024 * 1024 * 1024;

// Both ends of a connection on this machine, open.
struct Connection {
    TcpStream client;
    TcpStream server;
};

Connection connect() {
    auto listener = TcpListener::open({.address = wh::network::LOOPBACK});
    REQUIRE(listener.has_value());
    const std::optional<Endpoint> at = listener.value().local_endpoint();
    REQUIRE(at.has_value());
    TcpStream client("127.0.0.1", at.value().port);
    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        client.update();
        if (!server) {
            server = listener.value().accept();
        }
        return server.has_value() && client.state() == StreamState::OPEN;
    }));
    return {.client = std::move(client), .server = std::move(server).value()};
}

// Queues bytes on a connection whose other side reads nothing, until the
// system takes no more of them.
void fill(TcpStream& stream) {
    const std::vector<std::uint8_t> chunk(FILL_CHUNK);
    std::size_t queued = 0;
    while (stream.unsent() == 0 && queued < MOST_FILLED) {
        stream.send(chunk);
        queued += chunk.size();
        stream.update();
    }
    REQUIRE(stream.unsent() > 0);
}

}  // namespace

TEST_CASE("a closing connection is gone once its last bytes are out", "[wormnet]") {
    Connection connection = connect();
    const std::vector<std::uint8_t> last{'Q', 'U', 'I', 'T', '\n'};
    connection.client.send(last);
    connection.client.close();

    LeavingStreams leaving;
    CHECK(leaving.empty());
    leaving.add(std::move(connection.client), 1000);
    REQUIRE(until([&] {
        leaving.update(1000);
        return leaving.empty();
    }));

    // The other side has the bytes, and then the end.
    std::vector<std::uint8_t> arrived;
    REQUIRE(until([&] {
        const StreamState state = connection.server.update();
        const std::vector<std::uint8_t> more = connection.server.take_received();
        arrived.insert(arrived.end(), more.begin(), more.end());
        return state == StreamState::CLOSED;
    }));
    CHECK(arrived == last);
}

TEST_CASE("a closing connection whose bytes the other side never takes is dropped when its time is up", "[wormnet]") {
    Connection connection = connect();
    fill(connection.client);
    connection.client.close();
    REQUIRE(connection.client.update() == StreamState::OPEN);

    LeavingStreams leaving;
    leaving.add(std::move(connection.client), 1000);
    leaving.update(1000);
    CHECK_FALSE(leaving.empty());
    leaving.update(1000 + LEAVING_TIME_LIMIT - 1);
    CHECK_FALSE(leaving.empty());
    leaving.update(1000 + LEAVING_TIME_LIMIT);
    CHECK(leaving.empty());

    // Its connection went with it: the other side reads what the system
    // held and then the connection's end, closed or broken.
    REQUIRE(until([&] {
        const StreamState state = connection.server.update();
        static_cast<void>(connection.server.take_received());
        return state == StreamState::CLOSED || state == StreamState::FAILED;
    }));
}
