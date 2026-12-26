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
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace session = wh::protocol::session;
namespace sha256 = wh::protocol::sha256;

namespace {

using wh::protocol::test::Wire;

constexpr std::int32_t WORMHEAD_VERSION = 0x10000;

session::RoundNonce make_nonce(std::uint8_t seed) {
    session::RoundNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce.at(index) = static_cast<std::uint8_t>(seed + index * 3U);
    }

    return nonce;
}

sha256::Digest make_hash(std::uint8_t seed) {
    sha256::Digest digest{};
    digest.fill(seed);
    return digest;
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

TEST_CASE("round exchange preserves early next-round messages across IDLE and REVEALING", "[round][exchange]") {
    Wire wire;
    session::Session client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&wire.client_end})
            .value());
    session::RoundExchangeOptions options;
    options.max_payload_bytes = std::numeric_limits<std::size_t>::max();
    session::RoundExchange client_ex(client, options);

    const session::RoundNonce host_nonce = make_nonce(1);
    const session::RoundNonce peer2_nonce = make_nonce(2);
    session::RoundValidation host_rules;
    host_rules.expected_round = 0;
    host_rules.sender_slot = 0;
    session::RoundValidation peer2_rules;
    peer2_rules.expected_round = 0;
    peer2_rules.sender_slot = 2;
    const auto host_bytes = session::encode_round_payload(make_team_payload(0, 1, 2, 1ULL), host_rules).value();
    const auto peer2_bytes = session::encode_round_payload(make_team_payload(0, 2, 2, 2ULL), peer2_rules).value();
    const auto host_hash = session::round_commit_hash(0, 0, host_nonce, host_bytes);
    const auto peer2_hash = session::round_commit_hash(0, 2, peer2_nonce, peer2_bytes);
    const auto close0 =
        session::encode_close_list(
            {.round = 0, .entries = {{.peer = 0, .hash = host_hash}, {.peer = 2, .hash = peer2_hash}}}, 3)
            .value();
    const auto host_chunks = session::chunk_round_reveal(0, host_nonce, host_bytes).value();
    const auto peer2_chunks = session::chunk_round_reveal(0, peer2_nonce, peer2_bytes).value();

    // IDLE keeps round 0 messages queued until start_round(0).
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close0));
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::IDLE);
    CHECK_FALSE(client.round_inbound(0).empty());

    client_ex.start_round(0);
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::REVEALING);

    // Host's round 1 CLOSE_LIST arrives before peer 2's final round 0 reveal chunk.
    const auto close1 =
        session::encode_close_list({.round = 1, .entries = {{.peer = 0, .hash = host_hash}}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, host_chunks[0]));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, peer2_chunks[0]));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().verified.size() == 2);
    CHECK_FALSE(client.round_inbound(0).empty());

    client_ex.start_round(1);
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::REVEALING);
    CHECK(client_ex.result().accepted.size() == 1);
}

TEST_CASE("host owns peer-left decisions, buffers reveals before relay and announces prior disconnects",
          "[round][exchange]") {
    Wire first_wire;
    Wire second_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&first_wire.host_end, &second_wire.host_end})
            .value());
    session::Session client2(
        session::Setup::make({.peers = 3,
                              .local = 2,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&second_wire.client_end})
            .value());

    session::RoundExchange host_ex(host);
    session::RoundExchange client2_ex(client2);
    host_ex.start_round(0);
    client2_ex.start_round(0);

    // Peer 1 sends a multi-chunk reveal whose commit matches, then disconnects
    // after the host verifies it while MASK overtakes the relayed chunks.
    const session::RoundNonce peer1_nonce = make_nonce(5);
    session::RoundValidation peer1_rules;
    peer1_rules.expected_round = 0;
    peer1_rules.sender_slot = 1;
    const auto peer1_payload = make_team_payload(0, 2, 100, 1ULL, 40);
    const auto peer1_bytes = session::encode_round_payload(peer1_payload, peer1_rules).value();
    const auto peer1_hash = session::round_commit_hash(0, 1, peer1_nonce, peer1_bytes);
    const auto peer1_chunks = session::chunk_round_reveal(0, peer1_nonce, peer1_bytes).value();
    REQUIRE(peer1_chunks.size() >= 2);

    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(client2_ex.submit_local(make_nonce(2), make_team_payload(0, 3, 2, 4ULL)).has_value());
    client2_ex.tick();
    first_wire.host_end.inbox.push_back(session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                        session::encode_commit({.round = 0, .hash = peer1_hash})));
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);

    // Deliver CLOSE_LIST and host's reveal to client 2, then send client 2's
    // reveal back to the host.
    client2.service();
    client2_ex.tick();
    REQUIRE(client2_ex.phase() == session::RoundPhase::REVEALING);
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);

    // Detach wire peer so the test controls when peer 1's relayed chunks arrive.
    second_wire.host_end.peer = nullptr;

    // First chunk from peer 1 is buffered on the host (not relayed yet).
    const std::size_t sent_before_chunk = second_wire.host_end.sent.size();
    first_wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, peer1_chunks[0]));
    host.service();
    host_ex.tick();
    CHECK(host_ex.phase() == session::RoundPhase::REVEALING);
    CHECK(second_wire.host_end.sent.size() == sent_before_chunk);

    // Remaining chunks verify on the host and trigger relaying all chunks.
    for (std::size_t index = 1; index < peer1_chunks.size(); ++index) {
        first_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, peer1_chunks[index]));
    }
    for (int step = 0; step < 30 && host_ex.phase() != session::RoundPhase::COMPLETE; ++step) {
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(second_wire.host_end.sent.size() > sent_before_chunk);

    // MASK marking peer 1 gone arrives before peer 1's relayed chunks; client 2
    // must wait for the host's decision rather than dropping peer 1 itself.
    std::vector<std::vector<std::uint8_t>> peer1_relayed(
        second_wire.host_end.sent.begin() + static_cast<std::ptrdiff_t>(sent_before_chunk),
        second_wire.host_end.sent.end());
    second_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::MASK, .value = 0x05U}, {}));
    client2.service();
    client2_ex.tick();
    CHECK(client2_ex.phase() == session::RoundPhase::REVEALING);
    CHECK(client2_ex.result().left_peers.empty());

    for (const auto& msg : peer1_relayed) {
        second_wire.client_end.inbox.push_back(msg);
    }
    client2.service();
    client2_ex.tick();
    REQUIRE(client2_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client2_ex.result() == host_ex.result());

    // Round 1: host sees peer 1 disconnected and announces PEER_LEFT once
    // before CLOSE_LIST; round 2 must not repeat it.
    second_wire.host_end.peer = &second_wire.client_end;
    REQUIRE(host.set_peer_state(1, session::LeaveReason::LEFT));
    host_ex.start_round(1);
    client2_ex.start_round(1);
    REQUIRE(host_ex.submit_local(make_nonce(11), make_team_payload(1, 1, 2, 1ULL)).has_value());
    REQUIRE(client2_ex.submit_local(make_nonce(12), make_team_payload(1, 3, 2, 4ULL)).has_value());
    client2_ex.tick();
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);
    client2.service();
    client2_ex.tick();
    REQUIRE(client2_ex.phase() == session::RoundPhase::COMPLETE);
    for (int step = 0; step < 30 && host_ex.phase() != session::RoundPhase::COMPLETE; ++step) {
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(host_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(client2_ex.result() == host_ex.result());

    host_ex.start_round(2);
    REQUIRE(host_ex.submit_local(make_nonce(21), make_team_payload(2, 1, 2, 1ULL)).has_value());
    REQUIRE(host_ex.close_round());
    host_ex.tick();
    CHECK(host_ex.result().left_peers.empty());

    // Client also reacts when the host itself drops during REVEALING, and
    // rejects a CLOSE_LIST whose hash for the local peer does not match.
    Wire solo_wire;
    session::Session solo_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&solo_wire.client_end})
            .value());
    session::RoundExchange solo_ex(solo_client);
    solo_ex.start_round(0);
    REQUIRE(solo_ex.submit_local(make_nonce(30), make_team_payload(0, 2, 2, 1ULL)).has_value());
    // Client ignores COMMITTING PEER_LEFT for host, itself, or non-disconnect faults.
    solo_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    solo_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}, 3)
            .value()));
    solo_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    // Also cover a COMMITTING PEER_LEFT naming a peer that the CLOSE_LIST still lists.
    const auto bogus_close_with_left = session::encode_close_list({.round = 0,
                                                                   .entries = {{.peer = 0, .hash = make_hash(9)},
                                                                               {.peer = 1, .hash = make_hash(8)},
                                                                               {.peer = 2, .hash = make_hash(7)}}},
                                                                  3)
                                           .value();
    solo_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, bogus_close_with_left));
    solo_client.service();
    solo_ex.tick();
    REQUIRE(solo_ex.phase() == session::RoundPhase::REVEALING);
    // Host also marks peer 1 left in COMPLETE; client ignores PEER_LEFT there.
    REQUIRE(solo_client.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
    solo_ex.tick();
    CHECK(solo_ex.phase() == session::RoundPhase::HOST_LOST);
    CHECK(solo_ex.result().accepted.empty());
    CHECK(solo_ex.result().verified.empty());
    CHECK(solo_ex.result().left_peers.empty());
    // Calling tick() or start_round() after HOST_LOST stays HOST_LOST.
    solo_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    solo_client.service();
    solo_ex.tick();
    CHECK(solo_ex.phase() == session::RoundPhase::HOST_LOST);
    solo_ex.start_round(1);
    CHECK(solo_ex.phase() == session::RoundPhase::HOST_LOST);

    // Client also ignores PEER_LEFT while in COMPLETE.
    Wire done_wire;
    session::Session done_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&done_wire.client_end})
            .value());
    session::RoundExchange done_ex(done_client);
    done_ex.start_round(0);
    done_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
    done_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    done_client.service();
    done_ex.tick();
    CHECK(done_ex.phase() == session::RoundPhase::COMPLETE);
    // Losing host while COMPLETE also enters HOST_LOST.
    REQUIRE(done_client.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
    done_ex.tick();
    CHECK(done_ex.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("host drains multiple round chunks per tick and isolates a flooding peer", "[round][exchange]") {
    Wire flood_wire;
    Wire honest_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&flood_wire.host_end, &honest_wire.host_end})
            .value());
    host.enable_round_channel();

    const std::vector<std::uint8_t> big(900, 0x44);
    for (int i = 0; i < 12; ++i) {
        flood_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, big));
    }

    const auto honest_commit = session::encode_commit({.round = 0, .hash = make_hash(7)});
    honest_wire.host_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, honest_commit));

    // One service() call fills peer 1's inbound to >= 50% without stalling peer 2.
    host.service();
    CHECK(host.round_inbound(1).fill() >= 50);
    CHECK_FALSE(flood_wire.host_end.inbox.empty());
    REQUIRE_FALSE(host.round_inbound(2).empty());
    CHECK(std::ranges::equal(host.round_inbound(2).front(), honest_commit));

    // A second honest message still arrives while peer 1 remains saturated.
    honest_wire.host_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, honest_commit));
    host.service();
    CHECK(honest_wire.host_end.inbox.empty());
    host.pop_round_inbound(2);
    REQUIRE_FALSE(host.round_inbound(2).empty());
    CHECK(std::ranges::equal(host.round_inbound(2).front(), honest_commit));
    host.pop_round_inbound(2);
    CHECK(host.round_inbound(2).empty());

    // On a client, polling stops once any peer's round_inbound hits >= 50%.
    Wire client_wire;
    session::Session client(session::Setup::make({.peers = 2,
                                                  .local = 1,
                                                  .logic_version = WORMHEAD_VERSION,
                                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                 {&client_wire.client_end})
                                .value());
    client.enable_round_channel();
    for (int i = 0; i < 12; ++i) {
        client_wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, big));
    }
    client.service();
    CHECK(client.round_inbound(0).fill() >= 50);
    CHECK_FALSE(client_wire.client_end.inbox.empty());
}

TEST_CASE("client enters HOST_LOST without fake surrenders when host disconnects in COMMITTING", "[round][exchange]") {
    Wire wire;
    session::Session client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&wire.client_end})
            .value());
    session::RoundExchange client_ex(client);
    client_ex.start_round(0);

    // Host marks peer 2 disconnected, then drops before sending CLOSE_LIST.
    wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMMITTING);
    REQUIRE(client.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::HOST_LOST);
    CHECK(client_ex.result().accepted.empty());
    CHECK(client_ex.result().verified.empty());
    CHECK(client_ex.result().left_peers.empty());

    // Moving to the next round after host loss stays HOST_LOST.
    client_ex.start_round(1);
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("client applies round inbound backpressure after MASK clears a peer with a >16 KB reveal",
          "[round][exchange]") {
    Wire first_wire;
    Wire second_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&first_wire.host_end, &second_wire.host_end})
            .value());
    session::Session client2(
        session::Setup::make({.peers = 3,
                              .local = 2,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&second_wire.client_end})
            .value());

    session::RoundExchange host_ex(host);
    session::RoundExchange client2_ex(client2);
    host_ex.start_round(0);
    client2_ex.start_round(0);

    // Build a >16 KB reveal payload (>18 chunks at 960 bytes/chunk).
    const session::RoundNonce peer1_nonce = make_nonce(9);
    session::RoundValidation peer1_rules;
    peer1_rules.expected_round = 0;
    peer1_rules.sender_slot = 1;
    const auto peer1_payload = make_team_payload(0, 2, 600, 1ULL, 500);
    const auto peer1_bytes = session::encode_round_payload(peer1_payload, peer1_rules).value();
    REQUIRE(peer1_bytes.size() > session::INBOUND_CAPACITY);
    const auto peer1_hash = session::round_commit_hash(0, 1, peer1_nonce, peer1_bytes);
    const auto peer1_chunks = session::chunk_round_reveal(0, peer1_nonce, peer1_bytes).value();
    REQUIRE(peer1_chunks.size() > 17);

    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(client2_ex.submit_local(make_nonce(2), make_team_payload(0, 3, 2, 4ULL)).has_value());
    client2_ex.tick();
    first_wire.host_end.inbox.push_back(session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                        session::encode_commit({.round = 0, .hash = peer1_hash})));
    host.service();
    host_ex.tick();
    client2.service();
    client2_ex.tick();
    host.service();
    host_ex.tick();
    REQUIRE(client2_ex.phase() == session::RoundPhase::REVEALING);

    // Hold peer 1's relayed chunks until MASK marks peer 1 gone on client 2.
    second_wire.host_end.peer = nullptr;
    const std::size_t sent_before = second_wire.host_end.sent.size();
    for (const auto& chunk : peer1_chunks) {
        first_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk));
    }
    for (int step = 0; step < 30 && host_ex.phase() != session::RoundPhase::COMPLETE; ++step) {
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    // Drain all paced outbound reveal chunks onto the detached wire.
    for (int step = 0; step < 30 && (host_ex.pending_outbound() > 0 || host.round_outbound_fill() > 0); ++step) {
        host_ex.tick();
    }
    const std::size_t relayed_count = second_wire.host_end.sent.size() - sent_before;
    REQUIRE(relayed_count == peer1_chunks.size());

    second_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::MASK, .value = 0x05U}, {}));
    for (std::size_t index = sent_before; index < second_wire.host_end.sent.size(); ++index) {
        second_wire.client_end.inbox.push_back(second_wire.host_end.sent[index]);
    }

    // Consume MASK first (control packets end a client poll), then verify the
    // next service() stops at >= 50% fill for non-present peer 1 instead of
    // draining past 16 KB and dropping chunks.
    client2.service();
    CHECK_FALSE(client2.present(1));
    client2.service();
    CHECK(client2.round_inbound(1).fill() >= 50);
    CHECK_FALSE(second_wire.client_end.inbox.empty());

    for (int step = 0; step < 30 && client2_ex.phase() != session::RoundPhase::COMPLETE; ++step) {
        client2.service();
        client2_ex.tick();
    }

    REQUIRE(client2_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client2_ex.result() == host_ex.result());
}

TEST_CASE("blocked outbound link does not stall healthy peers and times out cleanly", "[round][exchange]") {
    Wire healthy_wire;
    Wire stalled_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&healthy_wire.host_end, &stalled_wire.host_end})
            .value());
    session::Session healthy(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&healthy_wire.client_end})
            .value());
    host.set_round_backlog_timeout(4);

    session::RoundExchange host_ex(host);
    session::RoundExchange healthy_ex(healthy);
    stalled_wire.host_end.backlog = 4096;

    // Peer 1 and host complete round 0 immediately while peer 2 is blocked.
    host_ex.start_round(0);
    healthy_ex.start_round(0);
    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(healthy_ex.submit_local(make_nonce(2), make_team_payload(0, 2, 2, 2ULL)).has_value());
    healthy_ex.tick();
    host.service();
    REQUIRE(host_ex.close_round());
    for (int step = 0; step < 3; ++step) {
        host_ex.tick();
        healthy.service();
        healthy_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(healthy_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(healthy_ex.result() == host_ex.result());
    CHECK(stalled_wire.host_end.sent.empty());
    CHECK(host.present(2));

    // After enough stalled service ticks, the host removes peer 2 cleanly.
    for (int tick = 0; tick < 4; ++tick) {
        host.service();
    }
    CHECK_FALSE(host.present(2));
    CHECK(host.round_outbound_fill() == 0);
    host_ex.tick();
    CHECK(host_ex.pending_outbound() == 0);

    // Per-peer queue validation and atomic broadcast failure on full queue.
    Wire first_wire;
    Wire second_wire;
    session::Session atomic_host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&first_wire.host_end, &second_wire.host_end})
            .value());
    session::Session solo_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&first_wire.client_end})
            .value());
    CHECK_FALSE(atomic_host.queue_round_to(1, 0, std::vector<std::uint8_t>{1}));
    atomic_host.enable_round_channel();
    solo_client.enable_round_channel();
    CHECK_FALSE(atomic_host.queue_round_to(3, 0, std::vector<std::uint8_t>{1}));
    CHECK_FALSE(atomic_host.queue_round_to(0, 0, std::vector<std::uint8_t>{1}));
    CHECK_FALSE(solo_client.queue_round_to(2, 1, std::vector<std::uint8_t>{1}));
    CHECK_FALSE(atomic_host.queue_round_to(1, 3, std::vector<std::uint8_t>{1}));
    CHECK_FALSE(atomic_host.queue_round_to(1, 0, {}));
    CHECK_FALSE(atomic_host.queue_round_to(1, 0, std::vector<std::uint8_t>(session::FRAME_CAPACITY + 1, 0)));

    // Transient send failure on peer 2 keeps its block for retry without
    // duplicating delivery to healthy peer 1.
    const std::vector<std::uint8_t> small{7, 8, 9};
    second_wire.host_end.send_error = 10035;
    atomic_host.set_round_backlog_timeout(0);
    REQUIRE(atomic_host.queue_round(small));
    atomic_host.drain_round_now();
    atomic_host.service();
    CHECK(first_wire.host_end.sent.size() == 1);
    CHECK(second_wire.client_end.inbox.empty());
    second_wire.host_end.send_error = 0;
    atomic_host.service();
    CHECK(first_wire.host_end.sent.size() == 1);
    CHECK(second_wire.client_end.inbox.size() == 1);
    REQUIRE(atomic_host.queue_round_from(1, small));
    atomic_host.drain_round_now();
    CHECK(first_wire.host_end.sent.size() == 1);
    CHECK(second_wire.client_end.inbox.size() == 2);

    // Fill peer 2 alone so atomic broadcast queue_round() returns false without
    // pushing a partial copy to peer 1.
    const std::vector<std::uint8_t> chunk(976, 0x2AU);
    std::size_t pushed = 0;
    while (atomic_host.queue_round_to(2, 0, chunk)) {
        ++pushed;
    }
    REQUIRE(pushed == 4);
    CHECK_FALSE(atomic_host.queue_round(chunk));
    CHECK(first_wire.host_end.sent.size() == 1);
    REQUIRE(atomic_host.set_peer_state(2, session::LeaveReason::LEFT));
    CHECK_FALSE(atomic_host.queue_round_to(2, 0, small));
    atomic_host.service();
    CHECK(atomic_host.queue_round(small));
    atomic_host.drain_round_now();
    CHECK(first_wire.host_end.sent.size() == 2);

    // Test BlockQueue::fits wraparound directly.
    session::BlockQueue ring(64);
    const std::vector<std::uint8_t> block20(20, 1);  // stride 28
    CHECK(ring.fits(block20.size()));
    REQUIRE(ring.push(block20));
    REQUIRE(ring.push(block20));  // write = 56, read = 0
    CHECK_FALSE(ring.fits(block20.size()));
    ring.pop();                   // read = 28, write = 56
    CHECK_FALSE(ring.fits(block20.size()));
    const std::vector<std::uint8_t> block12(12, 2);  // stride 20
    CHECK(ring.fits(block12.size()));
    REQUIRE(ring.push(block12));  // wrapped to 0: write = 20, read = 28
    CHECK_FALSE(ring.fits(block12.size()));
    CHECK_FALSE(ring.fits(1));  // stride 12: 20 + 12 >= 28
    ring.pop();                   // read = 0, write = 20
    CHECK(ring.fits(block20.size()));
}

TEST_CASE("client two rounds behind preserves future reveals and guards window overflow", "[round][exchange]") {
    Wire wire;
    session::Session client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&wire.client_end})
            .value());
    session::RoundExchange client_ex(client);
    client_ex.start_round(0);

    // Round 0 finishes cleanly.
    const auto close0 = session::encode_close_list({.round = 0, .entries = {}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close0));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);

    // While client A is still in round 0 COMPLETE, host closes round 1 omitting
    // A and B, then closes round 2 including B, and B's round 2 reveal arrives.
    const session::RoundNonce peer2_nonce = make_nonce(44);
    session::RoundValidation peer2_rules;
    peer2_rules.expected_round = 2;
    peer2_rules.sender_slot = 2;
    const auto peer2_payload = make_team_payload(2, 3, 2, 1ULL);
    const auto peer2_bytes = session::encode_round_payload(peer2_payload, peer2_rules).value();
    const auto peer2_hash = session::round_commit_hash(2, 2, peer2_nonce, peer2_bytes);
    const auto peer2_chunks = session::chunk_round_reveal(2, peer2_nonce, peer2_bytes).value();

    const auto close1 = session::encode_close_list({.round = 1, .entries = {}}, 3).value();
    const auto close2 =
        session::encode_close_list({.round = 2, .entries = {{.peer = 2, .hash = peer2_hash}}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close2));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, peer2_chunks[0]));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK_FALSE(client.round_inbound(0).empty());
    CHECK_FALSE(client.round_inbound(2).empty());

    // Advance to round 1: consumes close1 while retaining close2 and B's round 2 reveal.
    client_ex.start_round(1);
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().accepted.empty());
    CHECK_FALSE(client.round_inbound(2).empty());

    // Advance to round 2: consumes close2 and B's retained reveal cleanly.
    client_ex.start_round(2);
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(client_ex.result().verified.size() == 1);
    CHECK(client_ex.result().verified[0].peer == 2);
    CHECK(client_ex.result().verified[0].payload == peer2_payload);

    // A stale past-round message is dropped without disturbing round 2.
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close0));
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::COMPLETE);

    // A non-host peer sending beyond ROUND_FUTURE_WINDOW is ignored safely,
    // while the host advancing beyond the window enters HOST_LOST.
    const auto far_peer = session::encode_commit({.round = 2 + session::ROUND_FUTURE_WINDOW + 1, .hash = make_hash(1)});
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, far_peer));
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client.round_inbound(2).empty());

    const auto far_host =
        session::encode_close_list({.round = 2 + session::ROUND_FUTURE_WINDOW + 1, .entries = {}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, far_host));
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::HOST_LOST);

    // Starting a round on a client whose host already left enters HOST_LOST.
    Wire dead_wire;
    session::Session dead_client(session::Setup::make({.peers = 2,
                                                       .local = 1,
                                                       .logic_version = WORMHEAD_VERSION,
                                                       .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                      {&dead_wire.client_end})
                                     .value());
    REQUIRE(dead_client.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
    session::RoundExchange dead_ex(dead_client);
    dead_ex.start_round(0);
    CHECK(dead_ex.phase() == session::RoundPhase::HOST_LOST);
}
