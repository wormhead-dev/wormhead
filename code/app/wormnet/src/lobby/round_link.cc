// SPDX-License-Identifier: GPL-3.0-or-later
#include <lobby/round_link.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace wh::wormnet {

namespace {

// A link counts what its connection has not sent in a dword.
constexpr auto MOST_UNSENT = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

}  // namespace

RoundLink::RoundLink(protocol::framing::Receiver stream) : link_(std::move(stream)) {}

void RoundLink::lose() {
    if (!std::exchange(lost_, true)) {
        link_.lost();
    }
}

bool RoundLink::carry(network::TcpStream& connection, network::StreamState state) {
    link_.push(connection.take_received());
    if (state == network::StreamState::CLOSED || state == network::StreamState::FAILED) {
        const bool now = !lost_;
        lose();
        return now;
    }

    // What the socket still holds counts in the session's backlog, which
    // holds its sending back (StreamLink's own tests check the count).
    link_.set_unsent(static_cast<std::int32_t>(std::min(connection.unsent(), MOST_UNSENT)));
    const std::vector<std::uint8_t> bytes = link_.take_outgoing();
    if (!bytes.empty()) {
        connection.send(bytes);
    }

    if (link_.closes_transport()) {
        connection.close();
    }

    if (!bytes.empty()) {
        // To the system at once, as WA.exe sends.
        connection.update();
    }

    return false;
}

protocol::framing::Receiver RoundLink::take_back(network::TcpStream& connection) {
    if (link_.closes_transport()) {
        connection.close();
    } else if (const std::vector<std::uint8_t> bytes = link_.take_outgoing(); !bytes.empty()) {
        connection.send(bytes);
    }

    return link_.take_receiver();
}

}  // namespace wh::wormnet
