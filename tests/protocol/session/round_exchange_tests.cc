// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/session/stream_link.hh>

#include <support/session_links.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace session = wh::protocol::session;
namespace sha256 = wh::protocol::sha256;

namespace {

using wh::protocol::test::ScriptedLink;
using wh::protocol::test::Wire;

constexpr std::int32_t WORMHEAD_VERSION = 0x10000;

session::RoundNonce make_nonce(std::uint8_t seed) {
    session::RoundNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce.at(index) = static_cast<std::uint8_t>(seed + index * 3U);
    }

    return nonce;
}

session::RoundPayload make_team_payload(std::uint32_t round, std::uint8_t team, std::uint16_t frame_count,
                                        std::uint64_t action_bit, std::size_t rich_frames = 0) {
    session::RoundTeamInput input{.team = team, .frame_count = frame_count, .frames = {}};
    if (rich_frames == 0 && frame_count > 0 && action_bit != 0) {
        session::RoundActionFrame frame;
        frame.frame_index = 0;
        frame.held = {action_bit, 0};
        input.frames.push_back(frame);
    } else {
        for (std::size_t index = 0; index < rich_frames; ++index) {
            session::RoundActionFrame frame;
            frame.frame_index = static_cast<std::uint16_t>(index);
            frame.elapsed = static_cast<std::int32_t>(index + 1);
            frame.step_state = static_cast<std::int32_t>(index % 5);
            frame.online = (index & 1U) != 0;
            frame.pan_threshold = static_cast<std::int32_t>(index * 17U);
            frame.motion_dx = static_cast<std::int32_t>(index * 3U);
            frame.motion_dy = -static_cast<std::int32_t>(index * 2U);
            frame.held = {std::uint64_t{0x0102030405060708ULL} ^ (index * 0x1111ULL),
                          std::uint64_t{0x0000000000000001ULL} << (index % 40)};
            frame.repeated = {std::uint64_t{0x0000000000000001ULL} << (index % 60), 0};
            input.frames.push_back(frame);
        }
    }

    return {.round = round, .teams = {std::move(input)}};
}

struct Mesh {
    explicit Mesh(std::size_t peers, session::RoundExchangeOptions options = {}) : wires(peers - 1) {
        const std::vector<std::int32_t> versions(peers, WORMHEAD_VERSION);
        std::vector<session::Link*> host_links;
        for (std::size_t slot = 1; slot < peers; ++slot) {
            host_links.push_back(&wires[slot - 1].host_end);
        }

        sessions.push_back(std::make_unique<session::Session>(
            session::Setup::make(
                {.peers = peers, .local = 0, .logic_version = WORMHEAD_VERSION, .peer_versions = versions}, host_links)
                .value()));
        for (std::size_t slot = 1; slot < peers; ++slot) {
            sessions.push_back(std::make_unique<session::Session>(
                session::Setup::make(
                    {.peers = peers, .local = slot, .logic_version = WORMHEAD_VERSION, .peer_versions = versions},
                    {&wires[slot - 1].client_end})
                    .value()));
        }

        for (auto& s : sessions) {
            exchanges.push_back(std::make_unique<session::RoundExchange>(*s, options));
        }
    }

    void start_all(std::uint32_t round) {
        for (auto& ex : exchanges) {
            ex->start_round(round);
        }
    }

    void step() {
        for (auto& s : sessions) {
            s->service();
        }

        for (auto& ex : exchanges) {
            ex->tick();
        }
    }

    void pump(std::size_t ticks) {
        for (std::size_t tick = 0; tick < ticks; ++tick) {
            step();
        }
    }

    bool all_complete() const {
        return std::ranges::all_of(exchanges,
                                   [](const auto& ex) { return ex->phase() == session::RoundPhase::COMPLETE; });
    }

    std::vector<Wire> wires;
    std::vector<std::unique_ptr<session::Session>> sessions;
    std::vector<std::unique_ptr<session::RoundExchange>> exchanges;
};

session::RoundExchangeOptions three_peer_options() {
    session::RoundExchangeOptions options;
    options.team_owners = {0, 1, 2, -1, -1, -1};
    options.require_known_team_owner = true;
    return options;
}

}  // namespace

TEST_CASE("three peers complete a commit-reveal round identically and ignore idle hashes", "[round][exchange]") {
    Mesh mesh(3, three_peer_options());
    CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::IDLE);
    CHECK(mesh.sessions[0]->round_channel());
    CHECK(mesh.sessions[0]->round_outbound_fill() == 0);

    // Non-host cannot close, and submitting while IDLE is rejected.
    CHECK_FALSE(mesh.exchanges[1]->close_round());
    CHECK(mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 1, 1)).error() ==
          session::RoundError::WRONG_ROUND);

    mesh.start_all(0);
    const auto p0 = make_team_payload(0, 1, 10, 1ULL << 2);
    const auto p1 = make_team_payload(0, 2, 10, 1ULL << 4);
    const auto p2 = make_team_payload(0, 3, 10, 0);

    REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(10), p0).has_value());
    REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(20), p1).has_value());
    REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(30), p2).has_value());
    CHECK(mesh.exchanges[0]->local_submitted());
    CHECK(mesh.exchanges[0]->submit_local(make_nonce(11), p0).error() == session::RoundError::WRONG_ROUND);
    CHECK(mesh.exchanges[1]->submit_local(make_nonce(21), make_team_payload(0, 1, 1, 1)).error() ==
          session::RoundError::WRONG_ROUND);

    // Deliver client 1's real commit before injecting a later duplicate commit.
    mesh.exchanges[1]->tick();
    mesh.sessions[0]->service();
    const auto dup = session::encode_commit({.round = 0, .hash = sha256::Digest{}});
    mesh.wires[0].host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, dup));

    mesh.pump(12);
    REQUIRE(mesh.all_complete());

    const session::RoundResult expected = mesh.exchanges[0]->result();
    REQUIRE(expected.accepted.size() == 3);
    REQUIRE(expected.verified.size() == 3);
    CHECK(expected.left_peers.empty());
    CHECK(mesh.exchanges[1]->result() == expected);
    CHECK(mesh.exchanges[2]->result() == expected);
    CHECK(expected.verified[0].payload == p0);
    CHECK(expected.verified[1].payload == p1);
    CHECK(expected.verified[2].payload == p2);

    // Distinct nonces for identical idle payloads yield distinct commit hashes.
    session::RoundValidation rules;
    rules.expected_round = 1;
    rules.sender_slot = 2;
    const auto idle_bytes = session::encode_round_payload({.round = 1, .teams = {}}, rules).value();
    CHECK(session::round_commit_hash(1, 2, make_nonce(1), idle_bytes) !=
          session::round_commit_hash(1, 2, make_nonce(2), idle_bytes));
}

TEST_CASE("late peer excluded from close list plays empty input and forged close lists are ignored",
          "[round][exchange]") {
    session::RoundExchangeOptions options = three_peer_options();
    options.commit_timeout_ticks = 4;
    Mesh mesh(3, options);
    mesh.start_all(0);

    const auto p0 = make_team_payload(0, 1, 5, 1ULL);
    const auto p2 = make_team_payload(0, 3, 5, 2ULL);
    REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), p0).has_value());
    REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), p2).has_value());

    // Peer 1 attempts to forge a close list claiming to be host (slot 0).
    const auto forged = session::encode_close_list({.round = 0, .entries = {}}, 3).value();
    mesh.wires[0].host_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, forged));
    // Client 2 also receives a close list with non-host sender slot 1; ignored.
    mesh.wires[1].client_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, forged));

    mesh.pump(8);
    REQUIRE(mesh.all_complete());

    // Peer 1 submits late after the host closed the round (both API and wire ignored).
    CHECK(mesh.exchanges[1]->submit_local(make_nonce(2), make_team_payload(0, 2, 5, 4ULL)).error() ==
          session::RoundError::WRONG_ROUND);
    mesh.wires[0].host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
    mesh.pump(4);

    for (const auto& ex : mesh.exchanges) {
        const session::RoundResult result = ex->result();
        REQUIRE(result.accepted.size() == 2);
        CHECK(result.accepted[0].peer == 0);
        CHECK(result.accepted[1].peer == 2);
        REQUIRE(result.verified.size() == 2);
        CHECK(result.verified[0].peer == 0);
        CHECK(result.verified[1].peer == 2);
        CHECK(result.left_peers.empty());
    }
}

TEST_CASE("mismatched, unauthorized, malformed and disconnected reveals mark the peer as left", "[round][exchange]") {
    SECTION("hash mismatch") {
        Mesh mesh(3, three_peer_options());
        mesh.start_all(0);
        const auto p0 = make_team_payload(0, 1, 5, 1ULL);
        const auto p1 = make_team_payload(0, 2, 5, 2ULL);
        const auto p2 = make_team_payload(0, 3, 5, 4ULL);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), p0).has_value());
        REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), p1).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), p2).has_value());

        // Advance commit phase manually by closing right after commits arrive.
        mesh.pump(1);
        const auto tampered_payload = make_team_payload(0, 2, 5, 8ULL);
        session::RoundValidation r1;
        r1.expected_round = 0;
        r1.sender_slot = 1;
        r1.team_owners = {0, 1, 2, -1, -1, -1};
        r1.require_known_team_owner = true;
        const auto tampered_bytes = session::encode_round_payload(tampered_payload, r1).value();
        const auto tampered_chunks = session::chunk_round_reveal(0, make_nonce(2), tampered_bytes).value();
        mesh.wires[0].client_end.sent.clear();
        mesh.wires[0].host_end.inbox.clear();
        // Inject tampered reveal chunk directly onto the host link from peer 1.
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, tampered_chunks[0]));

        // Run a second fresh mesh where peer 1 commits a hash of p1 but sends tampered_chunks.
        Mesh cheat_mesh(3, three_peer_options());
        cheat_mesh.start_all(0);
        REQUIRE(cheat_mesh.exchanges[0]->submit_local(make_nonce(1), p0).has_value());
        REQUIRE(cheat_mesh.exchanges[2]->submit_local(make_nonce(3), p2).has_value());
        const auto fake_hash = sha256::Digest{0xAA, 0xBB};
        cheat_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = fake_hash})));
        cheat_mesh.pump(2);
        REQUIRE(cheat_mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
        cheat_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, tampered_chunks[0]));
        cheat_mesh.pump(8);

        REQUIRE(cheat_mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(cheat_mesh.exchanges[2]->phase() == session::RoundPhase::COMPLETE);
        CHECK(cheat_mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::HASH_MISMATCH}});
        CHECK(cheat_mesh.exchanges[2]->result().left_peers == cheat_mesh.exchanges[0]->result().left_peers);
        CHECK_FALSE(cheat_mesh.sessions[0]->playing(1));
    }

    SECTION("valid hash over unauthorized team payload") {
        Mesh mesh(3, three_peer_options());
        mesh.start_all(0);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 5, 1ULL)).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 5, 4ULL)).has_value());

        session::RoundValidation loose;
        loose.expected_round = 0;
        loose.sender_slot = 1;
        const auto bad_bytes = session::encode_round_payload(make_team_payload(0, 1, 5, 2ULL), loose).value();
        const auto nonce = make_nonce(9);
        const auto hash = session::round_commit_hash(0, 1, nonce, bad_bytes);
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = hash})));
        mesh.pump(2);
        const auto chunks = session::chunk_round_reveal(0, nonce, bad_bytes).value();
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunks[0]));
        mesh.pump(8);

        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[2]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});
        CHECK(mesh.exchanges[2]->result().left_peers == mesh.exchanges[0]->result().left_peers);
    }

    SECTION("malformed wire chunk and bad chunk during reveal") {
        Mesh mesh(3, three_peer_options());
        mesh.start_all(0);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 5, 1ULL)).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 5, 4ULL)).has_value());
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
        mesh.pump(2);
        // Garbage bytes that fail decode_round_message.
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{9}));
        mesh.pump(8);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});
        CHECK(mesh.exchanges[2]->result().left_peers == mesh.exchanges[0]->result().left_peers);

        Mesh bad_chunk_mesh(3, three_peer_options());
        bad_chunk_mesh.start_all(0);
        REQUIRE(bad_chunk_mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 5, 1ULL)).has_value());
        REQUIRE(bad_chunk_mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 5, 4ULL)).has_value());
        bad_chunk_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
        bad_chunk_mesh.pump(2);
        const auto chunks = session::chunk_round_reveal(0, make_nonce(4), std::vector<std::uint8_t>(1200, 1)).value();
        bad_chunk_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunks[0]));
        bad_chunk_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunks[0]));
        bad_chunk_mesh.pump(8);
        CHECK(bad_chunk_mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});
    }

    SECTION("disconnect after close list and reveal timeout") {
        session::RoundExchangeOptions timeout_options = three_peer_options();
        timeout_options.reveal_timeout_ticks = 5;
        Mesh mesh(3, timeout_options);
        mesh.start_all(0);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 5, 1ULL)).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 5, 4ULL)).has_value());
        mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
        mesh.pump(2);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
        // Disconnect peer 1 while its reveal is outstanding.
        mesh.wires[0].host_end.state = 0;
        mesh.pump(6);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[2]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
        CHECK(mesh.exchanges[2]->result().left_peers == mesh.exchanges[0]->result().left_peers);

        Mesh stall_mesh(3, timeout_options);
        stall_mesh.start_all(0);
        REQUIRE(stall_mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 5, 1ULL)).has_value());
        REQUIRE(stall_mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 5, 4ULL)).has_value());
        stall_mesh.wires[0].host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
        stall_mesh.pump(12);
        REQUIRE(stall_mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(stall_mesh.exchanges[2]->phase() == session::RoundPhase::COMPLETE);
        CHECK(stall_mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
    }
}

TEST_CASE("large multi-chunk reveals pace through backpressure and keep round+1 commits across rounds",
          "[round][exchange]") {
    Mesh mesh(3, three_peer_options());
    mesh.start_all(0);

    // 140 rich frames exceed both the 1,017-byte frame and the 0x1000 outbound queue.
    const auto large_host = make_team_payload(0, 1, 140, 0, 140);
    const auto large_c1 = make_team_payload(0, 2, 140, 0, 140);
    const auto large_c2 = make_team_payload(0, 3, 140, 0, 140);
    REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), large_host).has_value());
    REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), large_c1).has_value());
    REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), large_c2).has_value());

    // Wait for commits to finish, then stall client 1's send backlog above 75%
    // during the multi-chunk reveal.
    mesh.pump(2);
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
    mesh.wires[0].client_end.backlog = 3500;
    mesh.pump(4);
    CHECK((mesh.exchanges[1]->pending_outbound() > 0 || mesh.sessions[1]->round_outbound_fill() > 0));
    CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);

    mesh.wires[0].client_end.backlog = 0;
    mesh.pump(40);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified[0].payload == large_host);
    CHECK(mesh.exchanges[0]->result().verified[1].payload == large_c1);
    CHECK(mesh.exchanges[0]->result().verified[2].payload == large_c2);
    CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
    CHECK(mesh.exchanges[2]->result() == mesh.exchanges[0]->result());

    // Client 1 starts round 1 and commits before host finishes calling start_round(1).
    mesh.exchanges[1]->start_round(1);
    const auto r1_c1 = make_team_payload(1, 2, 8, 1ULL << 1);
    REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(51), r1_c1).has_value());
    // Inject stale round-0, far-future round-9 and malformed messages while host is COMPLETE.
    mesh.wires[1].host_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
    mesh.wires[1].host_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_commit({.round = 9, .hash = sha256::Digest{}})));
    mesh.wires[1].host_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{0xFF}));
    mesh.pump(2);
    // Early round-1 commit stayed queued until host started round 1.
    CHECK(mesh.sessions[0]->round_inbound(1).count() >= 1);

    mesh.exchanges[0]->start_round(1);
    mesh.exchanges[2]->start_round(1);
    const auto r1_host = make_team_payload(1, 1, 8, 1ULL << 0);
    const auto r1_c2 = make_team_payload(1, 3, 8, 1ULL << 3);
    REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(50), r1_host).has_value());
    REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(52), r1_c2).has_value());
    mesh.pump(10);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->round() == 1);
    CHECK(mesh.exchanges[0]->result().verified[0].payload == r1_host);
    CHECK(mesh.exchanges[0]->result().verified[1].payload == r1_c1);
    CHECK(mesh.exchanges[0]->result().verified[2].payload == r1_c2);
}

TEST_CASE("round channel stays disabled by default and rejects invalid sends and headers", "[round][exchange]") {
    Wire wire;
    session::Session host(
        session::Setup::make({.peers = 2, .local = 0, .logic_version = 500, .peer_versions = {500, 500}},
                             {&wire.host_end})
            .value());
    session::Session client(
        session::Setup::make({.peers = 2, .local = 1, .logic_version = 500, .peer_versions = {500, 500}},
                             {&wire.client_end})
            .value());

    CHECK_FALSE(host.round_channel());
    CHECK_FALSE(host.queue_round(std::vector<std::uint8_t>{1, 2}));
    CHECK_FALSE(client.queue_round_from(0, std::vector<std::uint8_t>{1, 2}));
    CHECK_FALSE(host.queue_round_from(9, std::vector<std::uint8_t>{1, 2}));

    // WA 3.8.1 session ignores PacketType::ROUND completely.
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{1, 2}));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{1, 2}));
    host.service();
    client.service();
    CHECK(host.round_inbound(1).empty());
    CHECK(client.round_inbound(0).empty());

    // Once enabled, invalid sizes and nonzero header value are dropped; client drops self-slot packets.
    host.enable_round_channel();
    client.enable_round_channel();
    CHECK_FALSE(host.queue_round({}));
    CHECK_FALSE(host.queue_round(std::vector<std::uint8_t>(session::FRAME_CAPACITY + 1, 0)));
    CHECK_FALSE(host.queue_round_from(2, std::vector<std::uint8_t>{1}));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{1, 2}));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 5, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{1, 2}));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 1}, std::vector<std::uint8_t>{1, 2}));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{}));
    wire.client_end.inbox.push_back(session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                                                    std::vector<std::uint8_t>(session::FRAME_CAPACITY + 1, 0)));
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 1}, std::vector<std::uint8_t>{1, 2}));
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{}));
    wire.host_end.inbox.push_back(session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                  std::vector<std::uint8_t>(session::FRAME_CAPACITY + 1, 0)));
    for (int i = 0; i < 5; ++i) {
        client.service();
    }
    for (int i = 0; i < 3; ++i) {
        host.service();
    }
    CHECK(client.round_inbound(0).empty());
    CHECK(host.round_inbound(1).empty());

    // A tiny non-empty round_outbound_ queue reports fill 1 rather than 0.
    CHECK(host.queue_round(std::vector<std::uint8_t>{42}));
    CHECK(host.round_outbound_fill() == 1);
    wire.host_end.send_error = 10054;
    host.drain_round_now();
    wire.host_end.send_error = 0;

    // Cover client listed without local commit, host send error reporting and out-of-phase PEER_LEFT.
    client.attach_engine();
    host.attach_engine();
    wire.host_end.send_error = 10054;
    CHECK(host.queue_round(std::vector<std::uint8_t>{1, 2}));
    host.drain_round_now();
    CHECK_FALSE(host.take_reports().empty());
    wire.host_end.send_error = 0;

    session::RoundExchange client_ex(client);
    client_ex.start_round(0);
    const auto self_close =
        session::encode_close_list({.round = 0, .entries = {{.peer = 1, .hash = sha256::Digest{}}}}, 2).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, self_close));
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}});

    // Host ignores non-commit / non-reveal packets cleanly; client ignores out-of-phase PEER_LEFT and forged sender.
    session::RoundExchange host_ex(host);
    CHECK_FALSE(host_ex.close_round());
    host_ex.start_round(0);
    CHECK(host_ex.submit_local(make_nonce(1), make_team_payload(1, 1, 1, 1)).error() ==
          session::RoundError::WRONG_ROUND);
    const auto late_left =
        session::encode_peer_left({.round = 0, .peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}, 2).value();
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, late_left));
    host.service();
    host_ex.tick();
    CHECK(host_ex.phase() == session::RoundPhase::COMMITTING);

    // Out-of-phase reveal chunk in COMMITTING is ignored (flush inbox cleanly first).
    const auto stray_chunk = session::chunk_round_reveal(0, make_nonce(1), {}).value();
    wire.host_end.inbox.clear();
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, stray_chunk[0]));
    host.service();
    host_ex.tick();
    CHECK(host_ex.phase() == session::RoundPhase::COMMITTING);

    // Commit from a non-playing (still-present) peer is ignored and skipped by auto-close.
    Wire leaving_wire;
    session::Session leaving_host(
        session::Setup::make({.peers = 2, .local = 0, .logic_version = 100, .peer_versions = {100, 100}},
                             {&leaving_wire.host_end})
            .value());
    session::RoundExchange leaving_ex(leaving_host);
    leaving_ex.start_round(0);
    REQUIRE(leaving_host.set_peer_state(1, session::LeaveReason::LEFT));
    REQUIRE(leaving_host.present(1));
    REQUIRE_FALSE(leaving_host.playing(1));
    leaving_wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_commit({.round = 0, .hash = sha256::Digest{}})));
    leaving_host.service();
    leaving_ex.tick();
    CHECK(leaving_ex.phase() == session::RoundPhase::COMMITTING);
    REQUIRE(leaving_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 1, 1)).has_value());
    leaving_ex.tick();
    CHECK(leaving_ex.phase() == session::RoundPhase::COMPLETE);

    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 1, 1)).has_value());
    REQUIRE(host_ex.close_round());
    CHECK(host_ex.phase() == session::RoundPhase::COMPLETE);
    // Malformed packet and stray reveal from non-listed peer 1 while COMPLETE.
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{9}));
    wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, stray_chunk[0]));
    host.service();
    host_ex.tick();

    // Stray reveal from a non-listed peer while in REVEALING (wait for peer 0's reveal).
    Wire rev_wire;
    session::Session rev_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&rev_wire.client_end})
            .value());
    session::RoundExchange rev_ex(rev_client);
    rev_ex.start_round(0);
    session::RoundValidation host_rules;
    host_rules.expected_round = 0;
    host_rules.sender_slot = 0;
    const auto host_bytes = session::encode_round_payload(make_team_payload(0, 1, 2, 1ULL), host_rules).value();
    const auto host_nonce = make_nonce(11);
    const auto host_hash = session::round_commit_hash(0, 0, host_nonce, host_bytes);
    const auto peer2_hash = session::round_commit_hash(0, 2, host_nonce, host_bytes);
    const auto rev_close =
        session::encode_close_list(
            {.round = 0, .entries = {{.peer = 0, .hash = host_hash}, {.peer = 2, .hash = peer2_hash}}}, 3)
            .value();
    const auto host_chunks = session::chunk_round_reveal(0, host_nonce, host_bytes).value();
    // Client ignores COMMIT and PEER_LEFT while in COMMITTING.
    rev_wire.client_end.inbox.push_back(session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                                                        session::encode_commit({.round = 0, .hash = host_hash})));
    rev_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, rev_close));
    // Duplicate CLOSE_LIST in REVEALING, malformed packet from already-verified host, and non-host PEER_LEFT.
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, rev_close));
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, host_chunks[0]));
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{9}));
    rev_wire.client_end.inbox.push_back(session::packet(
        {.slot = 2, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    // Duplicate reveal from already-verified host, and host PEER_LEFT naming already-verified host.
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, host_chunks[0]));
    rev_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    rev_client.service();
    rev_ex.tick();
    CHECK(rev_ex.phase() == session::RoundPhase::REVEALING);
    CHECK(rev_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}});

    // Also cover host polling stopping once round_inbound reaches >= 50% fill.
    Wire fill_wire;
    session::Session fill_host(session::Setup::make({.peers = 2,
                                                     .local = 0,
                                                     .logic_version = WORMHEAD_VERSION,
                                                     .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                    {&fill_wire.host_end})
                                   .value());
    fill_host.enable_round_channel();
    const std::vector<std::uint8_t> big(900, 0x33);
    for (int i = 0; i < 12; ++i) {
        fill_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, big));
    }
    for (int i = 0; i < 12; ++i) {
        fill_host.service();
    }
    CHECK(fill_host.round_inbound(1).fill() >= 50);
    const std::size_t left_in_inbox = fill_wire.host_end.inbox.size();
    fill_host.service();
    CHECK(fill_wire.host_end.inbox.size() == left_in_inbox);
}

TEST_CASE("round outbound queue fills without dropping blocks when backlog stalls draining", "[round][exchange]") {
    Wire wire;
    session::Session client(session::Setup::make({.peers = 2,
                                                  .local = 1,
                                                  .logic_version = WORMHEAD_VERSION,
                                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                 {&wire.client_end})
                                .value());
    client.enable_round_channel();
    wire.client_end.backlog = 3500;
    const std::vector<std::uint8_t> chunk(976, 0x5AU);
    std::size_t pushed = 0;
    while (client.queue_round(chunk)) {
        ++pushed;
    }

    CHECK(pushed == 4);
    CHECK(client.round_outbound_fill() > 0);
    client.drain_round_now();
    CHECK(wire.client_end.sent.empty());

    wire.client_end.backlog = 0;
    client.drain_round_now();
    CHECK(wire.client_end.sent.size() == 4);
    CHECK(client.round_outbound_fill() == 0);
}
