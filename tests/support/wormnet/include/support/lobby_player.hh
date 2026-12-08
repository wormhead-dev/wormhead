// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>

#include <support/quick_loopback.hh>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::test {

// A player a test plays in a hosted game: its connection to the game on
// this machine, and WA.exe's join and client lobby on it.
class LobbyPlayer {
public:
    // `schemes` must outlive the player.
    LobbyPlayer(std::string_view nick, std::string_view game_id, std::uint16_t port,
                const protocol::lobby::SchemeSource& schemes, std::optional<std::string> password = std::nullopt)
        : connection_("127.0.0.1", port)
        , client_({.nick = std::string(nick),
                   .game_id = std::string(game_id),
                   .password = std::move(password),
                   .flag = FLAG,
                   .version = {},
                   .seed = JOIN_SEED},
                  schemes, 0) {}

    // A frame of the player at `now`, unless it is held.
    void update(std::int64_t now) {
        if (held_) {
            return;
        }

        const network::StreamState state = connection_.update();
        if (state == network::StreamState::OPEN && !connected_) {
            connected_ = true;
            answer_at_once(connection_);
            client_.connected(now);
        }
        if (const std::vector<std::uint8_t> bytes = connection_.take_received(); !bytes.empty()) {
            client_.received(bytes, now);
        }
        if ((state == network::StreamState::CLOSED || state == network::StreamState::FAILED) && !lost_) {
            lost_ = true;
            client_.connection_lost();
        }
        client_.tick(now);
        if (const std::vector<std::uint8_t> bytes = client_.take_outgoing(); !bytes.empty()) {
            connection_.send(bytes);
        }
    }

    // Leaves, and closes the connection once what it says went out.
    void leave() {
        client_.leave();
        connection_.send(client_.take_outgoing());
        connection_.close();
    }

    // Says `line`, "TYPE:FROM:TO:TEXT", as WA.exe's lobby sends a chat
    // line, at once.
    void say(std::string_view line) {
        client_.say(line);
        connection_.send(client_.take_outgoing());
    }

    // Takes back the player's first team in the lobby, as a click on it in
    // WA.exe's team list does: false without one.
    bool take_back_team() {
        for (const protocol::lobby::LobbyTeam& team : client_.teams()) {
            if (static_cast<std::int8_t>(team.data[protocol::lobby::team::OWNER]) == client_.own_row()) {
                return client_.take_back_team(team.slot);
            }
        }

        return false;
    }

    // While held, the player neither reads nor says anything, so what is
    // sent to it waits in the connection.
    void hold(bool held) { held_ = held; }

    [[nodiscard]] const protocol::lobby::Client& client() const { return client_; }

    [[nodiscard]] protocol::lobby::Client& client() { return client_; }

    // Whether the connection ended.
    [[nodiscard]] bool gone() const { return lost_; }

private:
    // The player's country flag, the lists' first.
    static constexpr std::uint8_t FLAG = 1;
    // Any seed: the join request's numbers don't matter to the tests.
    static constexpr std::uint32_t JOIN_SEED = 7;

    network::TcpStream connection_;
    protocol::lobby::Client client_;
    bool connected_ = false;
    bool lost_ = false;
    bool held_ = false;
};

}  // namespace wh::test
