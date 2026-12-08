// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/wormnet/browse.hh>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wh::wormnet {

// How long a request may take, from the connection asked for to the end of
// the answer. The app's own limit: the pages are a few lines, and a server
// that has not sent them by then is told as one that cannot be reached.
inline constexpr std::int64_t HTTP_TIME_LIMIT = 15'000;

enum class FetchState : std::uint8_t {
    RUNNING,
    ANSWERED,
    FAILED,  // no connection, no answer in time, or one too long
};

// One request to a WormNET server: sent, and its answer read until the
// server closes the connection. A connection that breaks where it should
// close still gives its answer when the answer says how long it is and is
// that long; any other broken answer may be cut short, and is none. A
// request to a host with no name asks nobody, and fails at its first update.
class HttpFetch {
public:
    HttpFetch(const protocol::wormnet::HttpGet& get, std::int64_t now);

    // Moves the request on; called until it is no longer RUNNING.
    [[nodiscard]] FetchState update(std::int64_t now);

    // The answer's bytes, once it is ANSWERED.
    [[nodiscard]] const std::vector<std::uint8_t>& answer() const { return answer_; }

    // The address this machine asked from, "192.168.1.5", once the
    // connection opened; empty before, and with none.
    [[nodiscard]] const std::string& local_address() const { return local_address_; }

private:
    std::optional<network::TcpStream> stream_;
    std::vector<std::uint8_t> answer_;
    std::string local_address_;
    std::int64_t give_up_;
};

}  // namespace wh::wormnet
