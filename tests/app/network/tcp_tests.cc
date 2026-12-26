// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#else
#include <sys/ioctl.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// The tests' way to a host with several addresses (tcp_stream.hh).
struct wh::network::test::StreamAddresses {
    static TcpStream connect(std::vector<std::uint32_t>&& addresses, std::uint16_t port) {
        return {std::move(addresses), port};
    }
};

struct wh::network::test::StreamSocket {
    [[nodiscard]] static Socket::Handle handle(const TcpStream& stream) { return stream.socket_.handle(); }
};

using wh::network::Endpoint;
using wh::network::StreamState;
using wh::network::TcpListener;
using wh::network::TcpStream;
using wh::network::test::StreamAddresses;
using wh::test::until;

namespace {

// More than most systems take in one send.
constexpr std::size_t LARGE_SIZE = std::size_t{4} * 1024 * 1024;
// What fill() queues at a time, and the most it queues: far more than any
// system holds for a connection nobody reads.
constexpr std::size_t FILL_CHUNK = std::size_t{1} * 1024 * 1024;
constexpr std::size_t MOST_FILLED = std::size_t{1} * 1024 * 1024 * 1024;

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
    return bytes;
}

// A listener on a port of the system's choosing, on this machine only.
struct Listening {
    TcpListener listener;
    std::uint16_t port;
};

Listening listen() {
    auto listener = TcpListener::open({.address = wh::network::LOOPBACK});
    REQUIRE(listener.has_value());
    const std::optional<Endpoint> at = listener.value().local_endpoint();
    REQUIRE(at.has_value());
    return {.listener = std::move(listener).value(), .port = at.value().port};
}

// A port of this machine nobody listens on: it is free again once its
// listener is gone.
std::uint16_t free_port() {
    const Listening gone = listen();
    return gone.port;
}

// Both ends of a connection to `listening`, open.
struct Connection {
    TcpStream client;
    TcpStream server;
};

Connection connect(Listening& listening, std::string&& host = "127.0.0.1") {
    TcpStream client(std::move(host), listening.port);
    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        client.update();
        if (!server) {
            server = listening.listener.accept();
        }
        return server.has_value() && client.state() == StreamState::OPEN;
    }));
    return {.client = std::move(client), .server = std::move(server).value()};
}

// Updates both ends until `to` holds `size` bytes more, and gives them.
std::vector<std::uint8_t> receive(TcpStream& from, TcpStream& to, std::size_t size) {
    std::vector<std::uint8_t> received;
    REQUIRE(until([&] {
        from.update();
        to.update();
        const std::vector<std::uint8_t> more = to.take_received();
        received.insert(received.end(), more.begin(), more.end());
        return received.size() >= size;
    }));
    return received;
}

// Queues bytes on a connection whose other side reads nothing until the
// system takes no more of them, however much a system holds: some take a
// whole send while their buffers have room. What was queued.
std::size_t fill(TcpStream& stream) {
    const std::vector<std::uint8_t> chunk(FILL_CHUNK);
    std::size_t queued = 0;
    while (stream.unsent() == 0 && queued < MOST_FILLED) {
        stream.send(chunk);
        queued += chunk.size();
        stream.update();
    }
    REQUIRE(stream.unsent() > 0);
    return queued;
}

}  // namespace

TEST_CASE("a stream starts with no connection, and opens once the listener is reached", "[network]") {
    Listening listening = listen();
    TcpStream client("127.0.0.1", listening.port);
    CHECK(client.state() == StreamState::RESOLVING);
    CHECK_FALSE(client.local_endpoint().has_value());

    REQUIRE(until([&] { return client.update() == StreamState::OPEN; }));
    const std::optional<Endpoint> local = client.local_endpoint();
    REQUIRE(local.has_value());
    CHECK(local.value().address == wh::network::LOOPBACK);
    CHECK(local.value().port != listening.port);

    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        server = listening.listener.accept();
        return server.has_value();
    }));
    CHECK(server.value().state() == StreamState::OPEN);
}

TEST_CASE("a connection whose answer and end come in one update still knows its end", "[network]") {
    Listening listening = listen();
    TcpStream client("127.0.0.1", listening.port);
    client.send(bytes_of("question"));
    client.update();
    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        server = listening.listener.accept();
        return server.has_value();
    }));

    // The answer and the end are there before the client looks again.
    TcpStream& answering = server.value();
    answering.send(bytes_of("answer"));
    answering.close();
    REQUIRE(until([&] { return answering.update() == StreamState::CLOSED; }));
    REQUIRE(until([&] { return client.update() == StreamState::CLOSED; }));
    CHECK(client.take_received() == bytes_of("answer"));
    const std::optional<Endpoint> local = client.local_endpoint();
    REQUIRE(local.has_value());
    CHECK(local.value().address == wh::network::LOOPBACK);
}

TEST_CASE("each end of a connection knows the other while it is open", "[network]") {
    Listening listening = listen();
    TcpStream waiting("127.0.0.1", listening.port);
    CHECK_FALSE(waiting.remote_endpoint().has_value());

    Connection connection = connect(listening);
    const std::optional<Endpoint> client = connection.client.local_endpoint();
    REQUIRE(client.has_value());
    CHECK(connection.server.remote_endpoint() == client);
    CHECK(connection.client.remote_endpoint() == Endpoint{.address = wh::network::LOOPBACK, .port = listening.port});

    connection.client.close();
    CHECK_FALSE(connection.client.remote_endpoint().has_value());
}

TEST_CASE("an address written out is looked up nowhere: the stream's first update connects to it", "[network]") {
    Listening listening = listen();
    TcpStream client("127.0.0.1", listening.port);
    CHECK(client.update() != StreamState::RESOLVING);
    REQUIRE(until([&] { return client.update() == StreamState::OPEN; }));

    TcpStream nobody("127.0.0.1", free_port());
    CHECK(nobody.update() != StreamState::RESOLVING);
    REQUIRE(until([&] { return nobody.update() == StreamState::FAILED; }));
}

TEST_CASE("a host is reached by its name too", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening, "localhost");

    connection.client.send(bytes_of("by name"));
    CHECK(receive(connection.client, connection.server, 7) == bytes_of("by name"));
}

TEST_CASE("bytes go both ways, in the order they were queued", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    connection.client.send(bytes_of("GET /list "));
    connection.client.send(bytes_of("HTTP/1.0\r\n\r\n"));
    CHECK(receive(connection.client, connection.server, 22) == bytes_of("GET /list HTTP/1.0\r\n\r\n"));

    connection.server.send(bytes_of("<GAME>"));
    CHECK(receive(connection.server, connection.client, 6) == bytes_of("<GAME>"));
    CHECK(connection.client.take_received().empty());
}

TEST_CASE("bytes queued before the connection is open go out once it is", "[network]") {
    Listening listening = listen();
    TcpStream client("127.0.0.1", listening.port);
    client.send(bytes_of("early"));

    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        client.update();
        server = listening.listener.accept();
        return server.has_value();
    }));
    CHECK(receive(client, server.value(), 5) == bytes_of("early"));
}

TEST_CASE("more than the system takes at once arrives whole", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    std::vector<std::uint8_t> large(LARGE_SIZE);
    for (std::size_t at = 0; at < large.size(); ++at) {
        large[at] = static_cast<std::uint8_t>(at * 7U);
    }
    connection.client.send(large);
    CHECK(receive(connection.client, connection.server, large.size()) == large);
}

TEST_CASE("a stream counts the bytes the system has not taken yet", "[network]") {
    Listening listening = listen();
    TcpStream client("127.0.0.1", listening.port);
    CHECK(client.unsent() == 0);
    client.send(bytes_of("early"));
    CHECK(client.unsent() == 5);

    std::optional<TcpStream> server;
    REQUIRE(until([&] {
        client.update();
        if (!server) {
            server = listening.listener.accept();
        }
        return server.has_value() && client.unsent() == 0;
    }));

    // More than the connection holds stays counted while nobody reads it,
    // and goes once the other side does.
    const std::size_t queued = fill(client);
    CHECK(client.unsent() < queued);
    std::ignore = receive(client, server.value(), queued + 5);
    CHECK(client.unsent() == 0);

    // A stream that ended holds nothing: on a new connection, as the
    // system's buffers may have grown on this one.
    Connection ending = connect(listening);
    std::ignore = fill(ending.client);
    {
        const TcpStream dropped = std::move(ending.server);
    }
    REQUIRE(until([&] {
        const StreamState state = ending.client.update();
        return state == StreamState::FAILED || state == StreamState::CLOSED;
    }));
    CHECK(ending.client.unsent() == 0);
}

TEST_CASE("a close sends what was queued first, and the other side sees the end after it", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    connection.client.send(bytes_of("last words"));
    connection.client.close();
    // Closing, it takes nothing more.
    connection.client.send(bytes_of(" and more"));

    REQUIRE(until([&] {
        connection.client.update();
        return connection.server.update() == StreamState::CLOSED;
    }));
    CHECK(connection.client.state() == StreamState::CLOSED);
    CHECK(connection.server.take_received() == bytes_of("last words"));
    // Its end stays known.
    CHECK(connection.server.local_endpoint() == Endpoint{.address = wh::network::LOOPBACK, .port = listening.port});

    // A closed stream stays closed and queues nothing.
    connection.server.send(bytes_of("too late"));
    connection.server.close();
    CHECK(connection.server.update() == StreamState::CLOSED);
}

TEST_CASE("a close reads what arrived first, so the other side sees an end and no break", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    connection.server.send(bytes_of("parting"));
    connection.server.update();
    // Until the bytes are at the client's socket, which has not read them.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    connection.client.send(bytes_of("last words"));
    connection.client.close();
    REQUIRE(until([&] {
        connection.client.update();
        return connection.server.update() != StreamState::OPEN;
    }));
    CHECK(connection.server.state() == StreamState::CLOSED);
    CHECK(connection.server.take_received() == bytes_of("last words"));
    CHECK(connection.client.take_received() == bytes_of("parting"));
}

TEST_CASE("a close with nothing queued closes at once, even before the connection is open", "[network]") {
    Listening listening = listen();
    TcpStream early("127.0.0.1", listening.port);
    early.close();
    CHECK(early.state() == StreamState::CLOSED);
    CHECK(early.update() == StreamState::CLOSED);

    Connection connection = connect(listening);
    connection.server.close();
    CHECK(connection.server.state() == StreamState::CLOSED);
    REQUIRE(until([&] { return connection.client.update() == StreamState::CLOSED; }));
}

TEST_CASE("abort closes immediately and discards queued bytes", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    const std::size_t queued = fill(connection.client);
    REQUIRE(queued > 0);
    REQUIRE(connection.client.unsent() > 0);
    connection.client.abort();
    CHECK(connection.client.state() == StreamState::CLOSED);
    CHECK(connection.client.unsent() == 0);
    connection.client.abort();
    CHECK(connection.client.state() == StreamState::CLOSED);
    REQUIRE(until([&] {
        const StreamState state = connection.server.update();
        return state == StreamState::CLOSED || state == StreamState::FAILED;
    }));
}

TEST_CASE("a stream is dropped or closed while its host is still looked up", "[network]") {
    Listening listening = listen();
    for (int dropped = 0; dropped < 8; ++dropped) {
        const TcpStream stream("localhost", listening.port);
    }
    TcpStream closed("localhost", listening.port);
    closed.close();
    CHECK(closed.update() == StreamState::CLOSED);

    // The lookups left behind are in nobody's way.
    Connection connection = connect(listening, "localhost");
    connection.client.send(bytes_of("still here"));
    CHECK(receive(connection.client, connection.server, 10) == bytes_of("still here"));
}

TEST_CASE("a port nobody listens on fails the stream", "[network]") {
    TcpStream client("127.0.0.1", free_port());
    client.send(bytes_of("anyone?"));

    REQUIRE(until([&] { return client.update() == StreamState::FAILED; }));
    CHECK(client.take_received().empty());
    client.close();
    CHECK(client.update() == StreamState::FAILED);
}

TEST_CASE("a host's next address is tried when one takes no connection", "[network]") {
    Listening listening = listen();
    // 127.0.0.2 is this machine too, and the listener is not there.
    const std::uint32_t nobody = wh::network::LOOPBACK + 1;

    TcpStream client = StreamAddresses::connect({nobody, wh::network::LOOPBACK}, listening.port);
    REQUIRE(until([&] { return client.update() == StreamState::OPEN; }));

    // One address is enough to run out of them: Windows takes about two
    // seconds to tell of a connection refused on this machine.
    TcpStream lost = StreamAddresses::connect({nobody}, listening.port);
    REQUIRE(until([&] { return lost.update() == StreamState::FAILED; }));
}

TEST_CASE("a host with no name fails the stream", "[network]") {
    TcpStream client("", 80);

    REQUIRE(until([&] { return client.update() == StreamState::FAILED; }));
}

TEST_CASE("a connection the other side drops ends the stream", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);

    {
        const TcpStream dropped = std::move(connection.server);
    }
    REQUIRE(until([&] {
        // Sending into a dropped connection may break it before its end is read.
        connection.client.send(bytes_of("hello?"));
        const StreamState state = connection.client.update();
        return state == StreamState::CLOSED || state == StreamState::FAILED;
    }));
}

TEST_CASE("a listener accepts nothing while nobody connects", "[network]") {
    Listening listening = listen();

    CHECK_FALSE(listening.listener.accept().has_value());
}

TEST_CASE("a port a listener holds takes no second listener", "[network]") {
    const Listening listening = listen();

    const auto second = TcpListener::open({.address = wh::network::LOOPBACK, .port = listening.port});
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error() == wh::network::OpenError::NOT_BOUND);
}

namespace {

void set_receive_buffer(const TcpStream& stream, int bytes) {
    const wh::network::Socket::Handle handle = wh::network::test::StreamSocket::handle(stream);
    if (handle == wh::network::Socket::NONE) {
        return;
    }

#ifdef _WIN32
    static_cast<void>(setsockopt(static_cast<SOCKET>(handle), SOL_SOCKET, SO_RCVBUF,
                                 reinterpret_cast<const char*>(&bytes), static_cast<int>(sizeof(bytes))));
#else
    static_cast<void>(setsockopt(static_cast<int>(handle), SOL_SOCKET, SO_RCVBUF, &bytes, sizeof(bytes)));
#endif
}

std::size_t readable_bytes(const TcpStream& stream) {
    const wh::network::Socket::Handle handle = wh::network::test::StreamSocket::handle(stream);
    if (handle == wh::network::Socket::NONE) {
        return 0;
    }

#ifdef _WIN32
    u_long available = 0;
    if (ioctlsocket(static_cast<SOCKET>(handle), FIONREAD, &available) != 0) {
        return 0;
    }

    return static_cast<std::size_t>(available);
#else
    int available = 0;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): FIONREAD ioctl is POSIX C varargs
    if (ioctl(static_cast<int>(handle), FIONREAD, &available) != 0 || available <= 0) {
        return 0;
    }

    return static_cast<std::size_t>(available);
#endif
}

}  // namespace

TEST_CASE("read_limit_hit reports when update exhausts its read budget and clears once drained", "[network]") {
    Listening listening = listen();
    Connection connection = connect(listening);
    set_receive_buffer(connection.server, 512 * 1024);
    CHECK_FALSE(connection.server.read_limit_hit());

    const std::vector<std::uint8_t> burst(TcpStream::MAX_READ_PER_UPDATE + 4096, 0x42);
    connection.client.send(burst);
    REQUIRE(until([&] {
        connection.client.update();
        return connection.client.unsent() == 0;
    }));
    REQUIRE(until([&] { return readable_bytes(connection.server) >= burst.size(); }));

    std::ignore = connection.server.update();
    CHECK(connection.server.read_limit_hit());
    CHECK(connection.server.take_received().size() == TcpStream::MAX_READ_PER_UPDATE);

    std::ignore = connection.server.update();
    CHECK_FALSE(connection.server.read_limit_hit());
    CHECK(connection.server.take_received().size() == 4096);
}

TEST_CASE("a port takes a new listener as soon as the old one is gone", "[network]") {
    std::uint16_t port = 0;
    {
        Listening listening = listen();
        port = listening.port;
        Connection connection = connect(listening);
        // The side that closes first is the one whose port the system keeps for a while.
        connection.server.close();
        REQUIRE(until([&] { return connection.client.update() == StreamState::CLOSED; }));
    }

    CHECK(TcpListener::open({.address = wh::network::LOOPBACK, .port = port}).has_value());
}

TEST_CASE("an address that is not this machine's takes no listener", "[network]") {
    // 192.0.2.0/24 is kept for documentation: no machine has it.
    const auto listener = TcpListener::open({.address = 0xC000'0201});

    REQUIRE_FALSE(listener.has_value());
    CHECK(listener.error() == wh::network::OpenError::NOT_BOUND);
}
