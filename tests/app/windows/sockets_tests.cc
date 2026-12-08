// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/sockets.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace sockets = wh::windows::sockets;
using wh::test::until;

namespace {

constexpr std::uint32_t LOOPBACK = 0x7F00'0001;
// WA's question to the local network; any bytes would do.
constexpr std::array<std::uint8_t, 8> QUERY{8, 0, 0, 0, 0xD1, 0x07, 0, 0};

// A socket closed when the test ends.
class Opened {
public:
    explicit Opened(sockets::Handle handle) : handle_(handle) {}

    ~Opened() { close(); }

    Opened(const Opened&) = delete;
    Opened(Opened&&) = delete;
    Opened& operator=(const Opened&) = delete;
    Opened& operator=(Opened&&) = delete;

    [[nodiscard]] sockets::Handle handle() const { return handle_; }

    void close() {
        if (handle_ != sockets::NO_SOCKET) {
            sockets::close(handle_);
            handle_ = sockets::NO_SOCKET;
        }
    }

private:
    sockets::Handle handle_;
};

// Where a socket bound to a port of the system's choosing is.
sockets::Endpoint bound(const Opened& opened) {
    REQUIRE(opened.handle() != sockets::NO_SOCKET);
    REQUIRE(sockets::bind(opened.handle(), {.address = LOOPBACK, .port = 0}));
    const std::optional<sockets::Endpoint> at = sockets::local_endpoint(opened.handle());
    REQUIRE(at.has_value());
    return at.value();
}

}  // namespace

TEST_CASE("a datagram crosses from one socket to another", "[app]") {
    const Opened sending(sockets::open(sockets::Protocol::UDP));
    const Opened reading(sockets::open(sockets::Protocol::UDP));
    const sockets::Endpoint from = bound(sending);
    const sockets::Endpoint to = bound(reading);

    std::array<std::uint8_t, 16> buffer{};
    CHECK(sockets::receive_from(reading.handle(), buffer).transfer.outcome == sockets::Outcome::PENDING);

    const sockets::Transfer sent = sockets::send_to(sending.handle(), to, QUERY);
    REQUIRE(sent.outcome == sockets::Outcome::DONE);
    CHECK(sent.bytes == QUERY.size());

    sockets::Received received;
    REQUIRE(until([&] {
        received = sockets::receive_from(reading.handle(), buffer);
        return received.transfer.outcome == sockets::Outcome::DONE;
    }));
    REQUIRE(received.transfer.bytes == QUERY.size());
    CHECK(std::ranges::equal(QUERY, std::span(buffer).first(QUERY.size())));
    CHECK(received.from.address == LOOPBACK);
    CHECK(received.from.port == from.port);
}

TEST_CASE("a datagram nobody took does not stop the ones behind it", "[app]") {
    const Opened reading(sockets::open(sockets::Protocol::UDP));
    const Opened sending(sockets::open(sockets::Protocol::UDP));
    const sockets::Endpoint to = bound(reading);
    const sockets::Endpoint from = bound(sending);
    sockets::Endpoint nobody;
    {
        // The port is free again once its socket is gone.
        const Opened gone(sockets::open(sockets::Protocol::UDP));
        nobody = bound(gone);
    }

    // Winsock tells of the first datagram's refusal on the next read of the
    // socket that sent it.
    REQUIRE(sockets::send_to(reading.handle(), nobody, QUERY).outcome == sockets::Outcome::DONE);
    REQUIRE(sockets::send_to(sending.handle(), to, QUERY).outcome == sockets::Outcome::DONE);

    std::array<std::uint8_t, 16> buffer{};
    sockets::Received received;
    REQUIRE(until([&] {
        received = sockets::receive_from(reading.handle(), buffer);
        REQUIRE(received.transfer.outcome != sockets::Outcome::FAILED);
        return received.transfer.outcome == sockets::Outcome::DONE;
    }));
    CHECK(received.transfer.bytes == QUERY.size());
    CHECK(received.from.port == from.port);
}

TEST_CASE("a connection is made, knows both its ends, carries bytes and ends", "[app]") {
    const Opened listener(sockets::open(sockets::Protocol::TCP));
    const sockets::Endpoint at = bound(listener);
    REQUIRE(sockets::listen(listener.handle()));
    CHECK(sockets::accept(listener.handle()) == sockets::NO_SOCKET);

    Opened client(sockets::open(sockets::Protocol::TCP));
    REQUIRE(client.handle() != sockets::NO_SOCKET);
    REQUIRE(sockets::connect(client.handle(), at) != sockets::Outcome::FAILED);
    REQUIRE(until([&] { return sockets::connected(client.handle()) == sockets::Outcome::DONE; }));

    sockets::Handle accepted = sockets::NO_SOCKET;
    REQUIRE(until([&] {
        accepted = sockets::accept(listener.handle());
        return accepted != sockets::NO_SOCKET;
    }));
    const Opened server(accepted);

    // Each end knows the other: the client's port is the one the server's
    // connection came from.
    const std::optional<sockets::Endpoint> client_end = sockets::local_endpoint(client.handle());
    const std::optional<sockets::Endpoint> from = sockets::remote_endpoint(server.handle());
    REQUIRE(client_end.has_value());
    REQUIRE(from.has_value());
    CHECK(from.value().address == LOOPBACK);
    CHECK(from.value().port == client_end.value().port);
    const std::optional<sockets::Endpoint> to = sockets::remote_endpoint(client.handle());
    REQUIRE(to.has_value());
    CHECK(to.value().port == at.port);
    // A socket connected to nobody has no other end.
    CHECK_FALSE(sockets::remote_endpoint(listener.handle()).has_value());

    const std::vector<std::uint8_t> hello{'h', 'e', 'l', 'l', 'o'};
    const sockets::Transfer sent = sockets::send(client.handle(), hello);
    REQUIRE(sent.outcome == sockets::Outcome::DONE);
    REQUIRE(sent.bytes == hello.size());

    std::array<std::uint8_t, 16> buffer{};
    sockets::Transfer received;
    REQUIRE(until([&] {
        received = sockets::receive(server.handle(), buffer);
        return received.outcome != sockets::Outcome::PENDING;
    }));
    REQUIRE(received.outcome == sockets::Outcome::DONE);
    REQUIRE(received.bytes == hello.size());
    CHECK(std::ranges::equal(hello, std::span(buffer).first(hello.size())));

    client.close();
    REQUIRE(until([&] {
        received = sockets::receive(server.handle(), buffer);
        return received.outcome != sockets::Outcome::PENDING;
    }));
    CHECK(received.outcome == sockets::Outcome::CLOSED);
}

TEST_CASE("a name gives its addresses, and no name gives none", "[app]") {
    const std::vector<std::uint32_t> local = sockets::resolve("localhost");
    CHECK(std::ranges::contains(local, LOOPBACK));

    CHECK(sockets::resolve("").empty());
}
