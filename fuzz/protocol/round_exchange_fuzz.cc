// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::session::RoundExchange and Session's
// opt-in round channel. Feeds arbitrary PacketType::ROUND messages from
// untrusted peers into a 3-peer host and client, checking that statuses,
// round queues and close-list invariants always hold with no crashes.
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/session.hh>

#include <support/session_links.hh>

#include <algorithm>
#include <array>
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

void check_exchange(const session::RoundExchange& exchange, std::size_t peer_count) {
    // Only COMPLETE exposes a round result partition; HOST_LOST is terminal.
    if (exchange.phase() != session::RoundPhase::COMPLETE) {
        return;
    }

    const session::RoundResult result = exchange.result();
    std::array<bool, session::MAX_PEERS> accepted{};
    std::array<bool, session::MAX_PEERS> verified{};
    std::array<bool, session::MAX_PEERS> left{};

    bool has_prev = false;
    std::uint8_t prev = 0;
    for (const session::CloseEntry& entry : result.accepted) {
        require(entry.peer < peer_count);
        require(!has_prev || entry.peer > prev);
        has_prev = true;
        prev = entry.peer;
        accepted.at(entry.peer) = true;
    }

    has_prev = false;
    prev = 0;
    for (const session::VerifiedRoundPeer& entry : result.verified) {
        require(entry.peer < peer_count);
        require(accepted.at(entry.peer));
        require(!has_prev || entry.peer > prev);
        has_prev = true;
        prev = entry.peer;
        verified.at(entry.peer) = true;
    }

    has_prev = false;
    prev = 0;
    for (const session::RoundFault& entry : result.left_peers) {
        require(entry.peer < peer_count);
        require(!verified.at(entry.peer));
        require(!has_prev || entry.peer > prev);
        if (!accepted.at(entry.peer)) {
            require(entry.fault == session::RoundPeerFault::DISCONNECTED ||
                    entry.fault == session::RoundPeerFault::OTHER_VERSION);
        }

        has_prev = true;
        prev = entry.peer;
        left.at(entry.peer) = true;
    }

    for (std::size_t peer = 0; peer < peer_count; ++peer) {
        if (accepted.at(peer)) {
            require(verified.at(peer) != left.at(peer));
        }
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
    options.reveal_limit_ticks = 16;
    options.host_startup_ticks = 128;
    options.stall_ticks = 4;
    options.first_progress_ticks = 6;
    options.closing_grace_ticks = 2;
    options.host_silence_ticks = 64;
    options.progress_interval_ticks = 3;
    session::RoundExchange host_ex(host, options);
    session::RoundExchange client_ex(client, options);
    host_ex.start_round(0);
    client_ex.start_round(0);
    require(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    require(client_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());

    std::size_t at = 0;
    while (at + 3 <= input.size()) {
        const std::uint8_t control = input[at++];
        const std::size_t requested = std::size_t{input[at]} | (std::size_t{input[at + 1]} << 8);
        at += 2;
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

        if ((control & 0x10U) != 0) {
            host_ex.note_progress();
            client_ex.note_progress();
        }

        host.service();
        client.service();
        host_ex.tick();
        client_ex.tick();
        check_exchange(host_ex, 3);
        check_exchange(client_ex, 3);
        for (std::size_t peer = 0; peer < 3; ++peer) {
            const auto host_status = host.status(peer);
            require(host_status >= session::PeerStatus::GONE && host_status <= session::PeerStatus::PLAYING);
            require(host.round_inbound(peer).used() < host.round_inbound(peer).capacity());
            const auto client_status = client.status(peer);
            require(client_status >= session::PeerStatus::GONE && client_status <= session::PeerStatus::PLAYING);
            require(client.round_inbound(peer).used() < client.round_inbound(peer).capacity());
        }

        if (host_ex.phase() == session::RoundPhase::COMPLETE) {
            const std::uint32_t next = host_ex.round() + 1;
            host_ex.start_round(next);
            require(host_ex.submit_local({}, {.round = next, .teams = {}}).has_value());
        }

        if (client_ex.phase() == session::RoundPhase::COMPLETE) {
            const std::uint32_t next = client_ex.round() + 1;
            client_ex.start_round(next);
            require(client_ex.submit_local({}, {.round = next, .teams = {}}).has_value());
        }
    }

    return 0;
}
