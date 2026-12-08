// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>

#include <support/quick_loopback.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::test {

// A game's host on this machine that a test plays message by message, as
// WA.exe's host sends them: for what the app's own host never sends, as a
// start while the player isn't ready. It takes one player, and as it
// connects lets it into a lobby of two rows, the host's and the player's,
// with a team of the host's and a built-in scheme.
class ScriptedHost {
public:
    // The player's row in the lobby.
    static constexpr std::int32_t PLAYER_ROW = 1;

    ScriptedHost(std::string_view host, std::string_view player) : listener_(opened()) {
        list_.own_row = PLAYER_ROW;
        list_.players = 2;
        list_.teams = 1;
        list_.rows.at(0) = row(host);
        list_.rows.at(PLAYER_ROW) = row(player);
    }

    [[nodiscard]] std::uint16_t port() const {
        const std::optional<network::Endpoint> local = listener_.local_endpoint();
        REQUIRE(local.has_value());
        return local.value().port;
    }

    // A frame: the player let in as it connects, and what it sent kept.
    void update() {
        if (!player_) {
            player_ = listener_.accept();
            if (player_) {
                answer_at_once(*player_);
                let_in();
            }
        }

        if (player_) {
            const network::StreamState state = player_->update();
            const std::vector<std::uint8_t> bytes = player_->take_received();
            received.insert(received.end(), bytes.begin(), bytes.end());
            player_closed_ = state == network::StreamState::CLOSED || state == network::StreamState::FAILED;
        }
    }

    // The player's connection closed, or broke.
    [[nodiscard]] bool player_closed() const { return player_closed_; }

    // Sends `message` to the player, on the lobby's channel or on `channel`:
    // a round's packets go on the game's.
    void send(std::span<const std::uint8_t> message) { send(protocol::framing::Channel::LOBBY, message); }

    void send(protocol::framing::Channel channel, std::span<const std::uint8_t> message) {
        REQUIRE(player_.has_value());
        player_.value().send(protocol::framing::frame(channel, message));
    }

    // The player's connection closes, once what it holds went out.
    void close() {
        REQUIRE(player_.has_value());
        player_.value().close();
    }

    // What the player sent, framed, as it came.
    std::vector<std::uint8_t> received;

private:
    // WA.exe 3.8.1's logic version, and the built-in scheme the lobby plays.
    static constexpr std::int32_t VERSION = 500;
    static constexpr std::int32_t BUILTIN = 5;
    static constexpr std::uint8_t WORMS = 4;

    static network::TcpListener opened() {
        auto listener = network::TcpListener::open({.address = network::LOOPBACK, .port = network::ANY_PORT});
        REQUIRE(listener.has_value());
        return std::move(listener).value();
    }

    static void put_text(std::span<std::uint8_t> bytes, std::size_t at, std::string_view text) {
        std::ranges::transform(text, bytes.begin() + static_cast<std::ptrdiff_t>(at),
                               [](char letter) { return static_cast<std::uint8_t>(letter); });
    }

    static protocol::lobby::PlayerRow row(std::string_view nick) {
        namespace lobby = protocol::lobby;
        lobby::PlayerRow player{};
        put_text(player, lobby::row::NICK, nick);
        const lobby::VersionBlob blob = lobby::encode_version_info({});
        std::ranges::copy(blob, player.begin() + lobby::row::BLOB);
        player[lobby::row::FLAG] = 1;
        player[lobby::row::PRESENT] = 1;
        player[lobby::row::LOADED] = 1;
        return player;
    }

    void let_in() {
        namespace lobby = protocol::lobby;
        lobby::TeamData team{};
        team[lobby::team::OWNER] = 0;
        put_text(team, lobby::team::NAME, "Robaki");
        team[lobby::team::WORMS] = WORMS;
        team[lobby::team::ACTIVE] = 1;
        send(lobby::accepted(VERSION));
        send(lobby::player_list(list_));
        send(lobby::team_message({.slot = 0, .team = team}));
        send(lobby::builtin_scheme(BUILTIN));
    }

    network::TcpListener listener_;
    protocol::lobby::PlayerList list_;
    std::optional<network::TcpStream> player_;
    bool player_closed_ = false;
};

}  // namespace wh::test
