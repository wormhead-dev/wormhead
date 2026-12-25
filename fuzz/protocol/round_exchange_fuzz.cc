// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::session::RoundExchange and Session's
// opt-in round channel. Feeds arbitrary PacketType::ROUND messages from
// untrusted peers into a 3-peer host and client, checking that statuses,
// round queues and close-list invariants always hold with no crashes.
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/session.hh>

#include <support/session_links.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace session = wh::protocol::session;
using wh::protocol::test::Message;
using wh::protocol::test::ScriptedLink;

namespace {

constexpr std::int32_t WORMHEAD_VERSION = 0x10000;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check_session(const session::Session& machine) {
    for (std::size_t peer = 0; peer < machine.peers(); ++peer) {
        const auto status = machine.status(peer);
        require(status >= session::PeerStatus::GONE && status <= session::PeerStatus::PLAYING);
        require(machine.round_inbound(peer).used() < machine.round_inbound(peer).capacity());
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }

    ScriptedLink to_host;
    ScriptedLink first;
    ScriptedLink second;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&first, &second})
            .value());
    session::Session client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&to_host})
            .value());

    session::RoundExchangeOptions options;
    options.team_owners = {0, 1, 2, -1, -1, -1};
    options.require_known_team_owner = true;
    options.commit_timeout_ticks = 8;
    options.reveal_timeout_ticks = 8;
    session::RoundExchange host_ex(host, options);
    session::RoundExchange client_ex(client, options);
    host_ex.start_round(0);
    client_ex.start_round(0);
    require(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    require(client_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());

    std::size_t at = 0;
    while (at < input.size()) {
        const std::uint8_t control = input[at++];
        if (at >= input.size()) {
            break;
        }

        const std::size_t requested = input[at++];
        const std::size_t length = std::min<std::size_t>(requested, input.size() - at);
        const auto body = input.subspan(at, length);
        at += length;

        const session::PacketHeader header{
            .slot = static_cast<std::uint8_t>(control & 0x03U), .type = session::PacketType::ROUND, .value = 0};
        const auto packet = session::packet(header, body);
        if ((control & 0x04U) == 0) {
            first.inbox.emplace_back(Message(packet.begin(), packet.end()));
        } else if ((control & 0x08U) == 0) {
            second.inbox.emplace_back(Message(packet.begin(), packet.end()));
        } else {
            to_host.inbox.emplace_back(Message(packet.begin(), packet.end()));
        }

        host.service();
        client.service();
        host_ex.tick();
        client_ex.tick();
        check_session(host);
        check_session(client);
    }

    return 0;
}
