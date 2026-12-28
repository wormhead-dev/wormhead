// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>

#include <cstdint>
#include <vector>

namespace wh::wormnet {

// How long a connection that is closing may take to send its last bytes. The
// app's own limit: the bytes are a line of chat or a lobby message, and a
// machine that has not taken them by then is left without them.
inline constexpr std::int64_t LEAVING_TIME_LIMIT = 5'000;

// Connections that close behind their last bytes: each is gone once the
// system has taken them, or when its time is up.
class LeavingStreams {
public:
    // A stream told to close at `now`.
    void add(network::TcpStream&& stream, std::int64_t now);

    // Moves each stream on and drops those that ended or whose time is up.
    // What arrives on one is for nobody.
    void update(std::int64_t now);

    [[nodiscard]] bool empty() const { return leaving_.empty(); }

private:
    struct Leaving {
        network::TcpStream stream;
        std::int64_t give_up = 0;
    };

    std::vector<Leaving> leaving_;
};

}  // namespace wh::wormnet
