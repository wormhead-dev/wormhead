// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <server/http_fetch.hh>

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/wormnet/browse.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::wormnet {

// WormNET's games, read as protocol::wormnet::Browser reads them, over the
// app's sockets: one request to the server at a time, and the connection to
// its chat server while the channels are listed.
class ServerGames {
public:
    explicit ServerGames(protocol::wormnet::BrowseOptions&& options);

    void update(std::int64_t now);
    void refresh(std::int64_t now);

    // Whether a read ended since the last call. A read can start and end
    // within one update, as when the server refuses the connection at once.
    [[nodiscard]] bool take_read_ended();

    [[nodiscard]] const protocol::wormnet::Browser& browser() const { return browser_; }

private:
    void carry_out(std::int64_t now);
    void move_request(std::int64_t now);
    void move_chat(std::int64_t now);
    void move_leaving();
    // After each word to the browser: a read that ran and runs no more ended.
    void follow_read();

    protocol::wormnet::Browser browser_;
    std::optional<HttpFetch> request_;
    std::optional<network::TcpStream> chat_;
    bool chat_open_ = false;
    // The chat connections closing behind their last lines.
    std::vector<network::TcpStream> leaving_;
    bool reading_ = false;
    bool read_ended_ = false;
};

}  // namespace wh::wormnet
