// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/quick_loopback.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace wh::test {

// A WormNAT2 proxy of the test's own on this machine. It gives a host the
// game's port here, tells it of each player who connects to that port, and
// carries the player's bytes to the connection the host then makes, and the
// host's back.
class FakeWormnat {
public:
    // Every port of it at `address`, one of this machine's.
    explicit FakeWormnat(std::uint32_t address = network::LOOPBACK) : address_(address) {}

    FakeWormnat(const FakeWormnat&) = delete;
    FakeWormnat(FakeWormnat&&) = delete;
    FakeWormnat& operator=(const FakeWormnat&) = delete;
    FakeWormnat& operator=(FakeWormnat&&) = delete;
    ~FakeWormnat() = default;

    // Where a host's control connection is taken, and where the game's
    // players connect.
    [[nodiscard]] std::uint16_t port() const { return port_of(control_); }

    [[nodiscard]] std::uint16_t game_port() const { return port_of(game_); }

    // The first word a host is sent: the game's port, unless the test sets
    // another. 0 gives the game none.
    std::optional<std::uint16_t> first_word;
    // Takes a host and says nothing.
    bool silent = false;

    int hosts = 0;
    // The players the host was told of, and the ones it connected for.
    int told = 0;
    int carried = 0;

    // Tells the host of a player at `port`, whoever listens there.
    void tell_of(std::uint16_t port) {
        ++told;
        say(port);
    }

    // Ends the host's control connection.
    void hang_up() {
        if (host_) {
            host_->close();
        }
    }

    void update() {
        while (std::optional<network::TcpStream> stream = control_.accept()) {
            answer_at_once(*stream);
            ++hosts;
            host_ = std::move(stream);
            if (!silent) {
                say(first_word.value_or(game_port()));
            }
        }
        if (host_) {
            host_->update();
        }
        while (std::optional<network::TcpStream> player = game_.accept()) {
            answer_at_once(*player);
            Carried& carrying = carrying_.emplace_back(listening(address_), std::move(player).value());
            tell_of(port_of(carrying.door));
        }
        for (Carried& carrying : carrying_) {
            if (!carrying.host) {
                carrying.host = carrying.door.accept();
                if (carrying.host) {
                    answer_at_once(*carrying.host);
                }
                carried += carrying.host ? 1 : 0;
            }
            if (carrying.host) {
                carry(carrying.player, *carrying.host);
                carry(*carrying.host, carrying.player);
            }
        }
    }

private:
    // A player's connection, the port the host is told to connect to for
    // it, and the host's connection once it came.
    struct Carried {
        Carried(network::TcpListener&& host_door, network::TcpStream&& joined)
            : door(std::move(host_door))
            , player(std::move(joined)) {}

        network::TcpListener door;
        network::TcpStream player;
        std::optional<network::TcpStream> host;
    };

    static network::TcpListener listening(std::uint32_t address) {
        auto listener = network::TcpListener::open({.address = address});
        REQUIRE(listener.has_value());
        return std::move(listener).value();
    }

    static std::uint16_t port_of(const network::TcpListener& listener) {
        const std::optional<network::Endpoint> local = listener.local_endpoint();
        REQUIRE(local.has_value());
        return local.value().port;
    }

    // A word to the host, its low byte first.
    void say(std::uint16_t word) {
        constexpr unsigned BYTE = 0xFF;
        constexpr unsigned HIGH = 8;
        if (host_) {
            host_->send(std::array{static_cast<std::uint8_t>(word & BYTE), static_cast<std::uint8_t>(word >> HIGH)});
        }
    }

    // What `from` read goes to `to`, and its end with it.
    static void carry(network::TcpStream& from, network::TcpStream& to) {
        const network::StreamState state = from.update();
        to.send(from.take_received());
        if (state == network::StreamState::CLOSED || state == network::StreamState::FAILED) {
            to.close();
        }
    }

    std::uint32_t address_;
    network::TcpListener control_ = listening(address_);
    network::TcpListener game_ = listening(address_);
    std::optional<network::TcpStream> host_;
    std::vector<Carried> carrying_;
};

}  // namespace wh::test
