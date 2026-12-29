// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/session/stream_link.hh>

#include <support/session_links.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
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

// The most messages a host of three keeps for one peer.
constexpr std::size_t THREE_PEER_HOST_PENDING =
    std::max(session::ROUND_MAX_PENDING_OUTBOUND_MESSAGES, 3 * session::ROUND_MAX_CHUNKS);

session::RoundExchangeOptions three_peer_options() {
    session::RoundExchangeOptions options;
    options.team_owners = {0, 1, 2, -1, -1, -1};
    options.require_known_team_owner = true;
    return options;
}

constexpr std::size_t NEAR_LIMIT = session::ROUND_MAX_PAYLOAD_SIZE - 5;

// A payload of exactly NEAR_LIMIT bytes: a frame of new keys, presses and
// motion on every index, with a few longer motions to make up the last bytes.
session::RoundPayload make_near_limit(std::uint32_t rnd, std::uint8_t number) {
    constexpr std::size_t HEADERS = 11;
    constexpr std::size_t ENTRY = 36;
    constexpr std::size_t COUNT = (NEAR_LIMIT - HEADERS) / ENTRY;
    std::size_t missing = NEAR_LIMIT - HEADERS - COUNT * ENTRY;
    const auto motion = [&missing] {
        constexpr std::size_t MOST_EXTRA = 4;
        const std::size_t extra = std::min(missing, MOST_EXTRA);
        missing -= extra;
        return std::int32_t{1} << (7 * static_cast<int>(extra));
    };
    session::RoundTeamInput team{.team = number, .frame_count = static_cast<std::uint16_t>(COUNT), .frames = {}};
    for (std::size_t index = 0; index < COUNT; ++index) {
        session::RoundActionFrame frame;
        frame.frame_index = static_cast<std::uint16_t>(index);
        frame.motion_dx = motion();
        frame.motion_dy = motion();
        frame.held = {index + 1, index + 1};
        frame.repeated = {1, rnd};
        team.frames.push_back(frame);
    }

    return session::RoundPayload{.round = rnd, .teams = {std::move(team)}};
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

TEST_CASE("every peer enforces the longest recording a round takes", "[round][exchange]") {
    const auto play = [](std::uint16_t limit, std::uint16_t longest) {
        CAPTURE(limit, longest);
        session::RoundExchangeOptions options = three_peer_options();
        options.max_frames = limit;
        Mesh mesh(3, options);
        mesh.start_all(0);
        for (std::size_t slot = 0; slot < mesh.exchanges.size(); ++slot) {
            const auto team = static_cast<std::uint8_t>(slot + 1);
            const auto over = make_team_payload(0, team, static_cast<std::uint16_t>(longest + 1), 0);
            CHECK_FALSE(mesh.exchanges[slot]->submit_local(make_nonce(team), over).has_value());
            REQUIRE(mesh.exchanges[slot]
                        ->submit_local(make_nonce(team), make_team_payload(0, team, longest, 0))
                        .has_value());
        }

        mesh.pump(12);
        REQUIRE(mesh.all_complete());
        CHECK(mesh.exchanges[0]->result().verified.size() == 3);
        CHECK(mesh.exchanges[0]->result().left_peers.empty());
    };

    play(100, 100);
    // No limit goes past what a round's messages can hold.
    play(std::numeric_limits<std::uint16_t>::max(), static_cast<std::uint16_t>(session::ROUND_MAX_FRAMES));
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

    // Peer 1 attempts to forge a close list claiming to be host (slot 0); ignored by host.
    const auto forged = session::encode_close_list({.round = 0, .entries = {}}, 3).value();
    mesh.wires[0].host_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, forged));

    mesh.pump(8);
    REQUIRE(mesh.all_complete());

    // A client receiving a CLOSE_LIST with a non-host slot fails closed to HOST_LOST.
    Wire forged_wire;
    session::Session forged_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&forged_wire.client_end})
            .value());
    session::RoundExchange forged_ex(forged_client);
    forged_ex.start_round(0);
    forged_wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, forged));
    forged_client.service();
    forged_ex.tick();
    CHECK(forged_ex.phase() == session::RoundPhase::HOST_LOST);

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
    // Early round-1 commit is accepted cleanly once host starts round 1;
    // host ignores stale round-0, out-of-window round-9, and malformed packets.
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
    CHECK(client_ex.phase() == session::RoundPhase::HOST_LOST);
    CHECK(client_ex.result().accepted.empty());
    CHECK(client_ex.result().left_peers.empty());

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
    const auto rev_final =
        session::encode_round_final(
            {.round = 0, .verified = {0}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
            .value();
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, rev_close));
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, host_chunks[0]));
    rev_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    rev_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, rev_final));
    rev_client.service();
    rev_ex.tick();
    CHECK(rev_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(rev_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}});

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

    // Host's round 1 CLOSE_LIST and ROUND_FINAL arrive before peer 2's final round 0 reveal chunk.
    const auto close1 = session::encode_close_list({.round = 1, .entries = {}}, 3).value();
    const auto final1 = session::encode_round_final({.round = 1, .verified = {}, .left = {}}, 3).value();
    const auto final0 = session::encode_round_final({.round = 0, .verified = {0, 2}, .left = {}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, host_chunks[0]));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, final1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, final0));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, peer2_chunks[0]));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().verified.size() == 2);

    client_ex.start_round(1);
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().accepted.empty());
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
    for (int step = 0; step < 30 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                     client2_ex.phase() != session::RoundPhase::COMPLETE);
         ++step) {
        client2.service();
        client2_ex.tick();
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(client2_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(host_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(client2_ex.result() == host_ex.result());

    host_ex.start_round(2);
    REQUIRE(host_ex.submit_local(make_nonce(21), make_team_payload(2, 1, 2, 1ULL)).has_value());
    REQUIRE(host_ex.close_round());
    host_ex.tick();
    CHECK(host_ex.result().left_peers.empty());

    // Client fails closed to HOST_LOST on inconsistent host messages.
    auto make_solo = [](Wire& solo_wire) {
        return session::Session(
            session::Setup::make({.peers = 3,
                                  .local = 1,
                                  .logic_version = WORMHEAD_VERSION,
                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                 {&solo_wire.client_end})
                .value());
    };

    const auto check_host_lost = [&](auto&& feed) {
        Wire solo_wire;
        session::Session solo_client = make_solo(solo_wire);
        session::RoundExchange solo_ex(solo_client);
        solo_ex.start_round(0);
        feed(solo_client, solo_ex, solo_wire);
        CHECK(solo_ex.phase() == session::RoundPhase::HOST_LOST);
        CHECK(solo_ex.result().accepted.empty());
        CHECK(solo_ex.result().verified.empty());
        CHECK(solo_ex.result().left_peers.empty());
    };

    // Host sends COMMIT, PEER_LEFT(local), non-disconnect PEER_LEFT in COMMITTING,
    // CLOSE_LIST listing a left peer, or CLOSE_LIST with mismatched local hash.
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                                                     session::encode_commit({.round = 0, .hash = make_hash(1)})));
        c.service();
        ex.tick();
    });
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 2, .hash = make_hash(7)}}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        REQUIRE(ex.submit_local(make_nonce(30), make_team_payload(0, 2, 2, 1ULL)).has_value());
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 1, .hash = make_hash(8)}}}, 3).value()));
        c.service();
        ex.tick();
    });
    // Host sends invalid chunk, hash mismatch, invalid payload, malformed packet,
    // stray chunk, duplicate CLOSE_LIST, PEER_LEFT(0), PEER_LEFT on verified, or
    // PEER_LEFT in COMPLETE.
    session::RoundValidation host_rules;
    host_rules.expected_round = 0;
    host_rules.sender_slot = 0;
    const auto valid_host_bytes = session::encode_round_payload(make_team_payload(0, 1, 2, 1ULL), host_rules).value();
    const auto valid_host_nonce = make_nonce(15);
    const auto valid_host_hash = session::round_commit_hash(0, 0, valid_host_nonce, valid_host_bytes);
    const auto valid_host_chunks = session::chunk_round_reveal(0, valid_host_nonce, valid_host_bytes).value();
    const auto close_host_only =
        session::encode_close_list({.round = 0, .entries = {{.peer = 0, .hash = valid_host_hash}}}, 3).value();

    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{9}));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, valid_host_chunks[0]));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        const auto two = session::chunk_round_reveal(0, make_nonce(4), std::vector<std::uint8_t>(1200, 1)).value();
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, two[0]));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, two[0]));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        const auto wrong = session::chunk_round_reveal(0, make_nonce(99), valid_host_bytes).value();
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, wrong[0]));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        const std::vector<std::uint8_t> bad_payload{0xFF};
        const auto bad_hash = session::round_commit_hash(0, 0, valid_host_nonce, bad_payload);
        const auto bad_close =
            session::encode_close_list({.round = 0, .entries = {{.peer = 0, .hash = bad_hash}}}, 3).value();
        const auto bad_chunks = session::chunk_round_reveal(0, valid_host_nonce, bad_payload).value();
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, bad_close));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, bad_chunks[0]));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
        REQUIRE(ex.phase() == session::RoundPhase::COMPLETE);
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    // Cover non-host PEER_LEFT, duplicate COMMITTING PEER_LEFT, stray REVEAL_CHUNK
    // in REVEALING, and remaining apply_round_final validation branches.
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet(
            {.slot = 2, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([](session::Session& c, session::RoundExchange& ex, Wire& w) {
        const auto dup_left =
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value();
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, dup_left));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, dup_left));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, valid_host_chunks[0]));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {2}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        session::RoundValidation r2;
        r2.expected_round = 0;
        r2.sender_slot = 2;
        const auto p2_bytes = session::encode_round_payload(make_team_payload(0, 3, 2, 2ULL), r2).value();
        const auto p2_nonce = make_nonce(22);
        const auto p2_hash = session::round_commit_hash(0, 2, p2_nonce, p2_bytes);
        const auto p2_chunks = session::chunk_round_reveal(0, p2_nonce, p2_bytes).value();
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 2, .hash = p2_hash}}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, p2_chunks[0]));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}}},
                3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        const auto peer2_close =
            session::encode_close_list({.round = 0, .entries = {{.peer = 2, .hash = make_hash(4)}}}, 3).value();
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, peer2_close));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::HASH_MISMATCH}, 3)
                .value()));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}}},
                3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        REQUIRE(ex.submit_local(make_nonce(31), make_team_payload(0, 2, 2, 1ULL)).has_value());
        const auto self_hash = session::round_commit_hash(
            0, 1, make_nonce(31),
            session::encode_round_payload(make_team_payload(0, 2, 2, 1ULL), {.expected_round = 0, .sender_slot = 1})
                .value());
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 1, .hash = self_hash}}}, 3).value()));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 1, .fault = session::RoundPeerFault::INVALID_REVEAL}}},
                3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        session::RoundValidation r2;
        r2.expected_round = 0;
        r2.sender_slot = 2;
        const auto p2_bytes = session::encode_round_payload(make_team_payload(0, 3, 2, 2ULL), r2).value();
        const auto p2_nonce = make_nonce(22);
        const auto p2_hash = session::round_commit_hash(0, 2, p2_nonce, p2_bytes);
        const auto p2_chunks = session::chunk_round_reveal(0, p2_nonce, p2_bytes).value();
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 2, .hash = p2_hash}}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, p2_chunks[0]));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}}},
                3)
                .value()));
        c.service();
        ex.tick();
    });
    // Also cover host ignoring ROUND_FINAL and malformed packet while not WAITING_REVEAL,
    // plus saturating tick jump when phase_ticks_ > 0.
    Wire host_misc_wire;
    session::Session host_misc(session::Setup::make({.peers = 2,
                                                     .local = 0,
                                                     .logic_version = WORMHEAD_VERSION,
                                                     .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                    {&host_misc_wire.host_end})
                                   .value());
    session::RoundExchange host_misc_ex(host_misc);
    host_misc_ex.start_round(0);
    host_misc_ex.tick(5);
    host_misc_ex.tick(std::numeric_limits<std::uint32_t>::max());
    host_misc_wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 2).value()));
    host_misc_wire.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{0xFF}));
    host_misc.service();
    host_misc_ex.tick();
    CHECK(host_misc_ex.phase() == session::RoundPhase::COMMITTING);
    // Cover host clearing future storage for a non-playing peer without double-marking,
    // and host ignoring malformed packet during REVEALING from an omitted peer.
    Wire v100_wire;
    session::Session v100_host(
        session::Setup::make({.peers = 2, .local = 0, .logic_version = 100, .peer_versions = {100, 100}},
                             {&v100_wire.host_end})
            .value());
    session::RoundExchange v100_ex(v100_host);
    v100_ex.start_round(0);
    REQUIRE(v100_host.set_peer_state(1, session::LeaveReason::LEFT));
    const auto v100_commit = session::encode_commit({.round = 1, .hash = make_hash(5)});
    for (std::size_t count = 0; count <= session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER + 1; ++count) {
        v100_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, v100_commit));
        if (count % 40 == 39) {
            v100_host.service();
            v100_ex.tick();
        }
    }
    v100_host.service();
    v100_ex.tick();
    REQUIRE(v100_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(v100_ex.close_round());
    // Overflow peer 1's pending_outbound when already announced_left_ (logic_version 100).
    v100_wire.host_end.backlog = 4096;
    for (std::uint32_t rnd = 1; rnd < 300 && v100_host.present(1); ++rnd) {
        v100_ex.start_round(rnd);
        REQUIRE(v100_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd)), make_team_payload(rnd, 1, 2, 1ULL))
                    .has_value());
        static_cast<void>(v100_ex.close_round());
    }
    Wire omit_h_wire1;
    Wire omit_h_wire2;
    session::Session omit_h(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&omit_h_wire1.host_end, &omit_h_wire2.host_end})
            .value());
    session::RoundExchange omit_h_ex(omit_h);
    omit_h_ex.start_round(0);
    omit_h_wire2.host_end.inbox.push_back(session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                                                          session::encode_commit({.round = 0, .hash = make_hash(9)})));
    omit_h.service();
    omit_h_ex.tick();
    REQUIRE(omit_h_ex.close_round());
    REQUIRE(omit_h_ex.phase() == session::RoundPhase::REVEALING);
    omit_h_wire1.host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, std::vector<std::uint8_t>{0xFF}));
    omit_h.service();
    omit_h_ex.tick();
    CHECK(omit_h_ex.phase() == session::RoundPhase::REVEALING);
    // Cover client receiving PEER_LEFT for an already-VERIFIED peer in REVEALING,
    // non-DISCONNECTED PEER_LEFT for an omitted peer in REVEALING, and HOST_LOST
    // while processing a retained future message.
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        session::RoundValidation r2;
        r2.expected_round = 0;
        r2.sender_slot = 2;
        const auto p2_bytes = session::encode_round_payload(make_team_payload(0, 3, 2, 2ULL), r2).value();
        const auto p2_nonce = make_nonce(23);
        const auto p2_hash = session::round_commit_hash(0, 2, p2_nonce, p2_bytes);
        const auto p2_chunks = session::chunk_round_reveal(0, p2_nonce, p2_bytes).value();
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 0, .entries = {{.peer = 2, .hash = p2_hash}}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, p2_chunks[0]));
        c.service();
        ex.tick();
        REQUIRE(ex.phase() == session::RoundPhase::REVEALING);
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    // Cover client receiving non-DISCONNECTED PEER_LEFT for an omitted peer in REVEALING,
    // and client hitting HOST_LOST while processing a retained future message.
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 1, .entries = {}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 1, .entries = {}}, 3).value()));
        c.service();
        ex.tick();
        ex.start_round(1);
        ex.tick();
    });
    // Cover drop_undelivered_peers() when pending_outbound is non-empty.
    Wire pend_wire;
    session::Session pend_host(session::Setup::make({.peers = 2,
                                                     .local = 0,
                                                     .logic_version = WORMHEAD_VERSION,
                                                     .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                    {&pend_wire.host_end})
                                   .value());
    session::RoundExchange pend_ex(pend_host);
    pend_ex.start_round(0);
    REQUIRE(pend_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(pend_ex.close_round());
    CHECK(pend_ex.delivery_pending());
    pend_ex.drop_undelivered_peers();
    CHECK_FALSE(pend_host.present(1));
    // ROUND_FINAL contradictions: out-of-phase, duplicate, unverified peer, host
    // left, non-disconnected unaccepted left, missing accepted, missing earlier left.
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        const auto f = session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value();
        w.client_end.inbox.push_back(session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, f));
        w.client_end.inbox.push_back(session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, f));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {0}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 0, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::INVALID_REVEAL}}},
                3)
                .value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value()));
        c.service();
        ex.tick();
    });
    check_host_lost([&](session::Session& c, session::RoundExchange& ex, Wire& w) {
        w.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        w.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        c.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::COMPLETE);
        // Force a fresh check with host disconnect in COMPLETE.
        REQUIRE(c.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
        ex.tick();
    });
    // Also cover valid host PEER_LEFT(2, DISCONNECTED) for an omitted peer in REVEALING.
    Wire omitted_wire;
    session::Session omitted_client = make_solo(omitted_wire);
    session::RoundExchange omitted_ex(omitted_client);
    omitted_ex.start_round(0);
    omitted_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close_host_only));
    omitted_wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, valid_host_chunks[0]));
    omitted_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3).value()));
    omitted_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_round_final(
            {.round = 0, .verified = {0}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
            .value()));
    omitted_client.service();
    omitted_ex.tick();
    REQUIRE(omitted_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(omitted_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}});
    omitted_ex.start_round(1);
    CHECK(omitted_ex.phase() == session::RoundPhase::COMMITTING);
    omitted_ex.drop_undelivered_peers();
    omitted_ex.flush_outbound();
    REQUIRE(omitted_client.set_peer_state(0, session::LeaveReason::CONNECTION_LOST));
    omitted_ex.tick();
    CHECK(omitted_ex.phase() == session::RoundPhase::HOST_LOST);
    omitted_ex.flush_outbound();
    omitted_ex.tick();
    omitted_ex.start_round(2);
    CHECK(omitted_ex.phase() == session::RoundPhase::HOST_LOST);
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
    // Relayed reveal chunks plus the host's ROUND_FINAL message.
    REQUIRE(relayed_count == peer1_chunks.size() + 1);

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
    host.set_round_backlog_timeout(10);

    session::RoundExchange host_ex(host);
    session::RoundExchange healthy_ex(healthy);
    stalled_wire.host_end.backlog = 4096;

    // Peer 1 and host complete round 0 immediately while peer 2 is blocked.
    host_ex.start_round(0);
    healthy_ex.start_round(0);
    const auto host_payload = make_team_payload(0, 1, 2, 1ULL);
    const auto peer1_payload = make_team_payload(0, 2, 2, 2ULL);
    REQUIRE(host_ex.submit_local(make_nonce(1), host_payload).has_value());
    REQUIRE(healthy_ex.submit_local(make_nonce(2), peer1_payload).has_value());
    healthy_ex.tick();
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.close_round());
    CHECK(host_ex.delivery_pending());
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);
    for (int step = 0; step < 5; ++step) {
        host_ex.tick();
        healthy.service();
        healthy_ex.tick();
        host.service();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(healthy_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(host_ex.result().accepted.size() == 2);
    CHECK(host_ex.result().accepted[0].peer == 0);
    CHECK(host_ex.result().accepted[1].peer == 1);
    REQUIRE(host_ex.result().verified.size() == 2);
    CHECK(host_ex.result().verified[0].payload == host_payload);
    CHECK(host_ex.result().verified[1].payload == peer1_payload);
    CHECK(healthy_ex.result() == host_ex.result());
    CHECK(stalled_wire.host_end.sent.empty());
    CHECK(host.present(2));
    CHECK(host_ex.delivery_pending());
    host_ex.drop_undelivered_peers();
    CHECK_FALSE(host.present(2));
    CHECK_FALSE(host_ex.delivery_pending());

    // Cover delivery_pending() with backlog-only, idle drop_undelivered_peers(),
    // 1-peer host enable_round_channel(), and stall timeout expiry.
    Wire timeout_wire1;
    Wire timeout_wire2;
    session::Session timeout_host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&timeout_wire1.host_end, &timeout_wire2.host_end})
            .value());
    timeout_host.enable_round_channel();
    timeout_host.set_round_backlog_timeout(3);
    timeout_wire2.host_end.backlog = 4096;
    CHECK(timeout_host.has_pending_round_delivery());
    session::RoundExchange timeout_ex(timeout_host);
    timeout_ex.drop_undelivered_peers();
    CHECK(timeout_host.present(1));
    CHECK_FALSE(timeout_host.present(2));
    timeout_host.set_round_backlog_timeout(2);
    timeout_wire1.host_end.backlog = 4096;
    REQUIRE(timeout_host.queue_round_to(1, 0, std::vector<std::uint8_t>{1}));
    timeout_host.service();
    timeout_host.service();
    CHECK_FALSE(timeout_host.present(1));
    CHECK(timeout_host.round_outbound_fill() == 0);
    timeout_ex.drop_undelivered_peers();
    session::Session lone_host(
        session::Setup::make({.peers = 1, .local = 0, .logic_version = WORMHEAD_VERSION, .peer_versions = {500}}, {})
            .value());
    lone_host.enable_round_channel();
    CHECK(lone_host.round_outbound_fill() == 0);
    CHECK_FALSE(lone_host.has_pending_round_delivery());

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
    const auto final0 = session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close0));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, final0));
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
    const auto final1 = session::encode_round_final({.round = 1, .verified = {}, .left = {}}, 3).value();
    const auto close2 =
        session::encode_close_list({.round = 2, .entries = {{.peer = 2, .hash = peer2_hash}}}, 3).value();
    const auto final2 = session::encode_round_final({.round = 2, .verified = {2}, .left = {}}, 3).value();
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, final1));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, close2));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, final2));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, peer2_chunks[0]));
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);

    // Advance to round 1: consumes close1 + final1 while retaining round 2.
    client_ex.start_round(1);
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(client_ex.result().accepted.empty());

    // Advance to round 2: consumes close2, B's retained reveal, and deferred final2.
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

    // Sequential future CLOSE_LISTs 1..9 while staying in round 0 trigger HOST_LOST on round 9.
    Wire seq_wire;
    session::Session seq_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&seq_wire.client_end})
            .value());
    session::RoundExchange seq_ex(seq_client);
    seq_ex.start_round(0);
    for (std::uint32_t rnd = 1; rnd <= session::ROUND_FUTURE_WINDOW; ++rnd) {
        seq_wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = rnd, .entries = {}}, 3).value()));
    }
    seq_client.service();
    seq_ex.tick();
    CHECK(seq_ex.phase() == session::RoundPhase::COMMITTING);
    seq_wire.client_end.inbox.push_back(session::packet(
        {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
        session::encode_close_list({.round = session::ROUND_FUTURE_WINDOW + 1, .entries = {}}, 3).value()));
    seq_client.service();
    seq_ex.tick();
    CHECK(seq_ex.phase() == session::RoundPhase::HOST_LOST);

    // Future-storage message limit fails closed on client and drops offending peer on host.
    Wire cap_wire;
    session::Session cap_client(session::Setup::make({.peers = 2,
                                                      .local = 1,
                                                      .logic_version = WORMHEAD_VERSION,
                                                      .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                     {&cap_wire.client_end})
                                    .value());
    session::RoundExchange cap_ex(cap_client);
    cap_ex.start_round(0);
    const auto cap_msg = session::encode_close_list({.round = 1, .entries = {}}, 2).value();
    for (std::size_t count = 0; count <= session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER; ++count) {
        cap_wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, cap_msg));
        cap_client.service();
        cap_ex.tick();
    }
    CHECK(cap_ex.phase() == session::RoundPhase::HOST_LOST);

    // Future-storage byte limit fails closed on client (under the message limit).
    Wire fbytes_wire;
    session::Session fbytes_client(session::Setup::make({.peers = 2,
                                                         .local = 1,
                                                         .logic_version = WORMHEAD_VERSION,
                                                         .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                        {&fbytes_wire.client_end})
                                       .value());
    session::RoundExchange fbytes_ex(fbytes_client);
    fbytes_ex.start_round(0);
    const auto fbytes_chunks =
        session::chunk_round_reveal(1, make_nonce(44), std::vector<std::uint8_t>(session::ROUND_MAX_PAYLOAD_SIZE, 0x5A))
            .value();
    std::size_t fbytes_sent = 0;
    for (std::size_t copy = 0;
         copy <= session::ROUND_FUTURE_WINDOW && fbytes_ex.phase() != session::RoundPhase::HOST_LOST; ++copy) {
        const auto rnd = static_cast<std::uint32_t>((copy % session::ROUND_FUTURE_WINDOW) + 1);
        const auto chunks =
            copy == 0 ? fbytes_chunks
                      : session::chunk_round_reveal(rnd, make_nonce(static_cast<std::uint8_t>(44 + copy)),
                                                    std::vector<std::uint8_t>(session::ROUND_MAX_PAYLOAD_SIZE, 0x5A))
                            .value();
        for (const auto& chunk : chunks) {
            fbytes_wire.client_end.inbox.push_back(
                session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, chunk));
            fbytes_client.service();
            fbytes_ex.tick();
            ++fbytes_sent;
            if (fbytes_ex.phase() == session::RoundPhase::HOST_LOST) {
                break;
            }
        }
    }
    CHECK(fbytes_sent < session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER);
    CHECK(fbytes_ex.phase() == session::RoundPhase::HOST_LOST);

    Wire hcap_wire;
    session::Session hcap_host(session::Setup::make({.peers = 2,
                                                     .local = 0,
                                                     .logic_version = WORMHEAD_VERSION,
                                                     .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                    {&hcap_wire.host_end})
                                   .value());
    session::RoundExchange hcap_ex(hcap_host);
    hcap_ex.start_round(0);
    const auto hcap_commit = session::encode_commit({.round = 1, .hash = make_hash(3)});
    for (std::size_t count = 0; count <= session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER + 1; ++count) {
        hcap_wire.host_end.inbox.push_back(
            session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, hcap_commit));
        hcap_host.service();
        hcap_ex.tick();
    }
    CHECK_FALSE(hcap_host.playing(1));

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

TEST_CASE("client waits for host ROUND_FINAL even after receiving host reveal", "[round][exchange]") {
    Wire wire;
    session::Session host(session::Setup::make({.peers = 2,
                                                .local = 0,
                                                .logic_version = WORMHEAD_VERSION,
                                                .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                               {&wire.host_end})
                              .value());
    session::Session client(session::Setup::make({.peers = 2,
                                                  .local = 1,
                                                  .logic_version = WORMHEAD_VERSION,
                                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                 {&wire.client_end})
                                .value());
    session::RoundExchangeOptions options;
    options.reveal_timeout_ticks = 4;
    session::RoundExchange host_ex(host, options);
    session::RoundExchange client_ex(client, options);
    host_ex.start_round(0);
    client_ex.start_round(0);
    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
    REQUIRE(client_ex.submit_local(make_nonce(2), make_team_payload(0, 2, 2, 2ULL)).has_value());
    client_ex.tick();
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);

    // Block client outbound traffic so client's reveal cannot reach the host,
    // while allowing host's CLOSE_LIST and reveal through to the client.
    wire.client_end.backlog = 4096;
    client.service();
    client_ex.tick();
    REQUIRE(client_ex.phase() == session::RoundPhase::REVEALING);
    // Client has host's reveal and its own local payload, yet MUST stay in
    // REVEALING until ROUND_FINAL arrives.
    client_ex.tick(0);
    CHECK(client_ex.phase() == session::RoundPhase::REVEALING);

    // Host times out client (with saturating tick jump), closing the link and
    // producing ROUND_FINAL rejecting client 1. Client stays in REVEALING until
    // the transport disconnect arrives, then enters HOST_LOST.
    host_ex.tick(std::numeric_limits<std::uint32_t>::max());
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(host_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::REVEALING);
    wire.client_end.state = 0;
    client.service();
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("slow trickle peer exceeding pending outbound bound is dropped cleanly", "[round][exchange]") {
    Wire fast_wire;
    Wire slow_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.host_end, &slow_wire.host_end})
            .value());
    session::Session fast(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.client_end})
            .value());
    session::RoundExchange host_ex(host);
    session::RoundExchange fast_ex(fast);
    slow_wire.host_end.backlog = 4096;

    // Produce multiple large rounds where slow peer trickles 1 send slot per
    // round (resetting round_stall_ticks) until pending_outbound overflows during
    // enqueue_relay() (fast sends big reveals, host sends tiny ones).
    for (std::uint32_t rnd = 0; rnd < 100 && host.present(2); ++rnd) {
        host_ex.start_round(rnd);
        fast_ex.start_round(rnd);
        const auto big = make_team_payload(rnd, 2, 500, 0, 500);
        REQUIRE(host_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd + 1)), make_team_payload(rnd, 1, 2, 1ULL))
                    .has_value());
        REQUIRE(fast_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd + 20)), big).has_value());
        fast_ex.tick();
        host.service();
        host_ex.tick();
        static_cast<void>(host_ex.close_round());
        // Trickle one block out of peer 2's Session queue per round.
        slow_wire.host_end.backlog = 0;
        host.service();
        slow_wire.host_end.backlog = 4096;
        for (int step = 0; step < 60 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                         fast_ex.phase() != session::RoundPhase::COMPLETE);
             ++step) {
            host.service();
            host_ex.tick();
            fast.service();
            fast_ex.tick();
        }
        REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
        REQUIRE(fast_ex.phase() == session::RoundPhase::COMPLETE);
    }

    CHECK_FALSE(host.present(2));

    // Also cover host overflow during close_round() (CLOSE_LIST) while peer 2
    // is in the close list and near the pending_outbound message cap.
    Wire cl_fast_wire;
    Wire cl_slow_wire;
    session::Session cl_host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&cl_fast_wire.host_end, &cl_slow_wire.host_end})
            .value());
    session::RoundExchange cl_ex(cl_host);
    cl_slow_wire.host_end.backlog = 4096;
    for (std::uint32_t rnd = 0; rnd < 900 && cl_host.present(2); ++rnd) {
        cl_ex.start_round(rnd);
        REQUIRE(cl_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd)), make_team_payload(rnd, 1, 2, 1ULL))
                    .has_value());
        const auto p2 = make_team_payload(rnd, 3, 2, 1ULL);
        const auto p2_bytes = session::encode_round_payload(p2, {.expected_round = rnd, .sender_slot = 2}).value();
        const auto p2_hash = session::round_commit_hash(rnd, 2, make_nonce(1), p2_bytes);
        cl_slow_wire.host_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = rnd, .hash = p2_hash})));
        cl_host.service();
        cl_ex.tick();
        static_cast<void>(cl_ex.close_round());
    }
    CHECK_FALSE(cl_host.present(2));

    // Also verify client pending_outbound overflow by message count enters HOST_LOST.
    Wire client_wire;
    session::Session blocked_client(session::Setup::make({.peers = 2,
                                                          .local = 1,
                                                          .logic_version = WORMHEAD_VERSION,
                                                          .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                         {&client_wire.client_end})
                                        .value());
    session::RoundExchange blocked_ex(blocked_client);
    client_wire.client_end.backlog = 4096;
    for (std::uint32_t rnd = 0; rnd < 700 && blocked_ex.phase() != session::RoundPhase::HOST_LOST; ++rnd) {
        blocked_ex.start_round(rnd);
        REQUIRE(blocked_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd)), {.round = rnd, .teams = {}})
                    .has_value());
        blocked_ex.tick();
    }
    CHECK(blocked_ex.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("host future-message overflow preserves healthy rounds in COMMITTING, REVEALING and COMPLETE",
          "[round][exchange]") {
    const auto flood_future = [](Wire& peer2_wire, session::Session& host, session::RoundExchange& host_ex) {
        const auto future_commit = session::encode_commit({.round = 1, .hash = make_hash(9)});
        for (std::size_t count = 0; count <= session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER; ++count) {
            peer2_wire.host_end.inbox.push_back(
                session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, future_commit));
            host.service();
            host_ex.tick();
        }
    };

    SECTION("COMMITTING") {
        Mesh mesh(3);
        mesh.start_all(0);
        const auto p0 = make_team_payload(0, 1, 2, 1ULL);
        const auto p1 = make_team_payload(0, 2, 2, 2ULL);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), p0).has_value());
        REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), p1).has_value());
        flood_future(mesh.wires[1], *mesh.sessions[0], *mesh.exchanges[0]);
        CHECK_FALSE(mesh.sessions[0]->playing(2));
        mesh.pump(12);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}});
    }

    SECTION("REVEALING with peer already verified") {
        Mesh mesh(3);
        mesh.start_all(0);
        const auto p0 = make_team_payload(0, 1, 2, 1ULL);
        const auto p1 = make_team_payload(0, 2, 2, 2ULL);
        const auto p2 = make_team_payload(0, 3, 2, 4ULL);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), p0).has_value());
        REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), p1).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), p2).has_value());
        mesh.exchanges[1]->tick();
        mesh.exchanges[2]->tick();
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
        // Deliver peer 2's reveal while withholding peer 1's reveal so peer 2 is VERIFIED.
        mesh.sessions[2]->service();
        mesh.exchanges[2]->tick();
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        flood_future(mesh.wires[1], *mesh.sessions[0], *mesh.exchanges[0]);
        CHECK_FALSE(mesh.sessions[0]->playing(2));
        mesh.pump(12);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
        CHECK(mesh.exchanges[0]->result().verified.size() == 3);
        CHECK(mesh.exchanges[0]->result().left_peers.empty());

        // Round 1 announces peer 2 as DISCONNECTED.
        mesh.exchanges[0]->start_round(1);
        mesh.exchanges[1]->start_round(1);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(10), make_team_payload(1, 1, 2, 1ULL)).has_value());
        REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(11), make_team_payload(1, 2, 2, 2ULL)).has_value());
        mesh.pump(12);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}});
        CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
    }

    SECTION("COMPLETE") {
        Mesh mesh(3);
        mesh.start_all(0);
        REQUIRE(mesh.exchanges[0]->submit_local(make_nonce(1), make_team_payload(0, 1, 2, 1ULL)).has_value());
        REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), make_team_payload(0, 2, 2, 2ULL)).has_value());
        REQUIRE(mesh.exchanges[2]->submit_local(make_nonce(3), make_team_payload(0, 3, 2, 4ULL)).has_value());
        mesh.pump(12);
        REQUIRE(mesh.all_complete());
        const session::RoundResult expected = mesh.exchanges[0]->result();
        flood_future(mesh.wires[1], *mesh.sessions[0], *mesh.exchanges[0]);
        CHECK_FALSE(mesh.sessions[0]->playing(2));
        mesh.pump(4);
        CHECK(mesh.exchanges[0]->result() == expected);
        CHECK(mesh.exchanges[1]->result() == expected);
        CHECK(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
    }
}

TEST_CASE("six-peer simultaneous large reveals complete identically on every healthy peer", "[round][exchange]") {
    constexpr std::size_t PEERS = 6;
    Mesh mesh(PEERS);
    mesh.start_all(0);
    for (std::size_t slot = 0; slot < PEERS; ++slot) {
        const auto payload = make_team_payload(0, static_cast<std::uint8_t>(slot + 1), 1500, 0, 1500);
        const auto encoded = session::encode_round_payload(
            payload, {.expected_round = 0, .sender_slot = static_cast<std::uint8_t>(slot)});
        REQUIRE(encoded.has_value());
        REQUIRE(encoded->size() > 50000);
        REQUIRE(encoded->size() <= session::ROUND_MAX_PAYLOAD_SIZE);
        REQUIRE(
            mesh.exchanges[slot]->submit_local(make_nonce(static_cast<std::uint8_t>(slot + 1)), payload).has_value());
    }

    mesh.pump(300);
    REQUIRE(mesh.all_complete());
    const session::RoundResult expected = mesh.exchanges[0]->result();
    REQUIRE(expected.verified.size() == PEERS);
    CHECK(expected.left_peers.empty());
    for (std::size_t slot = 1; slot < PEERS; ++slot) {
        CHECK(mesh.exchanges[slot]->result() == expected);
    }
}

TEST_CASE("client rejects non-host ROUND_FINAL in current and future rounds", "[round][exchange]") {
    Wire wire;
    session::Session client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&wire.client_end})
            .value());
    session::RoundExchange ex(client);
    ex.start_round(0);
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 3).value()));
    client.service();
    ex.tick();
    CHECK(ex.phase() == session::RoundPhase::HOST_LOST);

    Wire future_wire;
    session::Session future_client(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&future_wire.client_end})
            .value());
    session::RoundExchange future_ex(future_client);
    future_ex.start_round(0);
    future_wire.client_end.inbox.push_back(
        session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_round_final({.round = 1, .verified = {}, .left = {}}, 3).value()));
    future_client.service();
    future_ex.tick();
    CHECK(future_ex.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("client fails closed when a previously departed peer reappears in a later round", "[round][exchange]") {
    const auto make_after_peer2_left = [&](Wire& wire, session::Session& client, session::RoundExchange& ex) {
        ex.start_round(0);
        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        client.service();
        ex.tick();
        REQUIRE(ex.phase() == session::RoundPhase::COMPLETE);
        ex.start_round(1);
    };

    const auto make_client = [](Wire& wire) {
        return session::Session(
            session::Setup::make({.peers = 3,
                                  .local = 1,
                                  .logic_version = WORMHEAD_VERSION,
                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                 {&wire.client_end})
                .value());
    };

    // Delayed round-0 reveal chunk from peer 2 is safely ignored in round 1.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        make_after_peer2_left(wire, client, ex);
        const std::vector<std::uint8_t> old_payload{1, 2, 3};
        const auto old_chunk = session::chunk_round_reveal(0, make_nonce(1), old_payload).value()[0];
        wire.client_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, old_chunk));
        client.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::COMMITTING);
    }
    // Reappearing in CLOSE_LIST -> HOST_LOST.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        make_after_peer2_left(wire, client, ex);
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 1, .entries = {{.peer = 2, .hash = make_hash(1)}}}, 3).value()));
        client.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::HOST_LOST);
    }
    // Reappearing via PEER_LEFT in COMMITTING -> HOST_LOST.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        make_after_peer2_left(wire, client, ex);
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 1, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        client.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::HOST_LOST);
    }
    // Reappearing via PEER_LEFT in REVEALING -> HOST_LOST.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        make_after_peer2_left(wire, client, ex);
        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 1, .entries = {}}, 3).value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 1, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        client.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::HOST_LOST);
    }
    // Reappearing in ROUND_FINAL::left -> HOST_LOST.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        make_after_peer2_left(wire, client, ex);
        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 1, .entries = {}}, 3).value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 1, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        client.service();
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::HOST_LOST);
    }
    // Retained future CLOSE_LIST naming a peer that departed in round 0 -> HOST_LOST on replay.
    {
        Wire wire;
        session::Session client = make_client(wire);
        session::RoundExchange ex(client);
        ex.start_round(0);
        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_close_list({.round = 0, .entries = {}}, 3).value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_peer_left({.round = 0, .peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}, 3)
                .value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_round_final(
                {.round = 0, .verified = {}, .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
                .value()));
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = 1, .entries = {{.peer = 2, .hash = make_hash(1)}}}, 3).value()));
        client.service();
        ex.tick();
        REQUIRE(ex.phase() == session::RoundPhase::COMPLETE);
        ex.start_round(1);
        ex.tick();
        CHECK(ex.phase() == session::RoundPhase::HOST_LOST);
    }
}

TEST_CASE("slow recipient overflow during REVEALING preserves its already-verified payload", "[round][exchange]") {
    // Or its connection was lost, and the others know already.
    const bool lost = GENERATE(false, true);
    CAPTURE(lost);
    Wire fast_wire;
    Wire slow_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.host_end, &slow_wire.host_end})
            .value());
    session::Session fast(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.client_end})
            .value());
    session::RoundExchange host_ex(host);
    session::RoundExchange fast_ex(fast);
    // Only the messages kept for it may drop the slow peer here, not the time.
    host.set_round_backlog_timeout(0);
    slow_wire.host_end.backlog = 4096;

    // Fill peer 2's outbound cursor close to the message limit while keeping peer 2 connected.
    constexpr std::size_t NEARLY_FULL = THREE_PEER_HOST_PENDING - 8;
    std::uint32_t final_round = 0;
    for (; final_round < 400 && host_ex.pending_outbound() < NEARLY_FULL; ++final_round) {
        host_ex.start_round(final_round);
        fast_ex.start_round(final_round);
        REQUIRE(host_ex
                    .submit_local(make_nonce(static_cast<std::uint8_t>(final_round)),
                                  make_team_payload(final_round, 1, 2, 1ULL))
                    .has_value());
        REQUIRE(fast_ex
                    .submit_local(make_nonce(static_cast<std::uint8_t>(final_round + 100)),
                                  make_team_payload(final_round, 2, 2, 2ULL))
                    .has_value());
        fast_ex.tick();
        host.service();
        host_ex.tick();
        static_cast<void>(host_ex.close_round());
        for (int step = 0; step < 20 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                         fast_ex.phase() != session::RoundPhase::COMPLETE);
             ++step) {
            host.service();
            host_ex.tick();
            fast.service();
            fast_ex.tick();
        }
        REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
        REQUIRE(fast_ex.phase() == session::RoundPhase::COMPLETE);
    }
    REQUIRE(host.present(2));
    REQUIRE(host_ex.pending_outbound() >= NEARLY_FULL);

    // On final_round, peer 2 reveals and becomes VERIFIED first; then peer 1 sends
    // a multi-chunk reveal whose relay overflows peer 2's outbound message limit.
    host_ex.start_round(final_round);
    fast_ex.start_round(final_round);
    const auto p2 = make_team_payload(final_round, 3, 2, 4ULL);
    const auto p2_bytes = session::encode_round_payload(p2, {.expected_round = final_round, .sender_slot = 2}).value();
    const auto p2_nonce = make_nonce(55);
    const auto p2_hash = session::round_commit_hash(final_round, 2, p2_nonce, p2_bytes);
    const auto p2_chunks = session::chunk_round_reveal(final_round, p2_nonce, p2_bytes).value();

    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(final_round, 1, 2, 1ULL)).has_value());
    REQUIRE(fast_ex.submit_local(make_nonce(2), make_team_payload(final_round, 2, 300, 0, 300)).has_value());
    fast_ex.tick();
    if (lost) {
        REQUIRE(host.set_peer_state(2, session::LeaveReason::CONNECTION_LOST));
    } else {
        slow_wire.host_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_commit({.round = final_round, .hash = p2_hash})));
    }

    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);
    REQUIRE(host.present(2));
    // Verify peer 2 before peer 1's large reveal arrives.
    for (const auto& chunk : p2_chunks) {
        slow_wire.host_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, chunk));
    }
    host.service();
    host_ex.tick();
    // Now deliver peer 1's reveal chunks; relaying them overflows peer 2.
    for (int step = 0; step < 30 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                     fast_ex.phase() != session::RoundPhase::COMPLETE);
         ++step) {
        fast.service();
        fast_ex.tick();
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(fast_ex.phase() == session::RoundPhase::COMPLETE);
    // A lost connection has its own time to close.
    CHECK(host.present(2) == lost);
    CHECK(host_ex.result().verified.size() == (lost ? 2U : 3U));
    CHECK(host_ex.result().left_peers.size() == (lost ? 1U : 0U));
    CHECK(fast_ex.result() == host_ex.result());
}

TEST_CASE("committed slow peer overflowing on CLOSE_LIST sends one PEER_LEFT and keeps healthy client in sync",
          "[round][exchange]") {
    Wire fast_wire;
    Wire slow_wire;
    session::Session host(
        session::Setup::make({.peers = 3,
                              .local = 0,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.host_end, &slow_wire.host_end})
            .value());
    session::Session fast(
        session::Setup::make({.peers = 3,
                              .local = 1,
                              .logic_version = WORMHEAD_VERSION,
                              .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION, WORMHEAD_VERSION}},
                             {&fast_wire.client_end})
            .value());
    session::RoundExchange host_ex(host);
    session::RoundExchange fast_ex(fast);
    // Only the messages kept for it may drop the slow peer here, not the time.
    host.set_round_backlog_timeout(0);
    slow_wire.host_end.backlog = 4096;

    // Advance peer 2's outbound count to exactly the most the host keeps for it,
    // using 2-message (empty close list) and 3-message (host-only) rounds.
    std::uint32_t rnd = 0;
    for (; rnd < 900 && host_ex.pending_outbound() < THREE_PEER_HOST_PENDING; ++rnd) {
        host_ex.start_round(rnd);
        fast_ex.start_round(rnd);
        const std::size_t remaining = THREE_PEER_HOST_PENDING - host_ex.pending_outbound();
        if (remaining == 3) {
            REQUIRE(host_ex.submit_local(make_nonce(static_cast<std::uint8_t>(rnd)), make_team_payload(rnd, 1, 2, 1ULL))
                        .has_value());
        }
        static_cast<void>(host_ex.close_round());
        for (int step = 0; step < 10 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                         fast_ex.phase() != session::RoundPhase::COMPLETE);
             ++step) {
            host.service();
            host_ex.tick();
            fast.service();
            fast_ex.tick();
        }
        REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
        REQUIRE(fast_ex.phase() == session::RoundPhase::COMPLETE);
    }
    REQUIRE(host.present(2));
    REQUIRE(host_ex.pending_outbound() == THREE_PEER_HOST_PENDING);

    // On rnd, peer 2 commits, then close_round() overflows peer 2 precisely on CLOSE_LIST.
    host_ex.start_round(rnd);
    fast_ex.start_round(rnd);
    const auto p2 = make_team_payload(rnd, 3, 2, 4ULL);
    const auto p2_bytes = session::encode_round_payload(p2, {.expected_round = rnd, .sender_slot = 2}).value();
    const auto p2_hash = session::round_commit_hash(rnd, 2, make_nonce(77), p2_bytes);
    REQUIRE(host_ex.submit_local(make_nonce(1), make_team_payload(rnd, 1, 2, 1ULL)).has_value());
    REQUIRE(fast_ex.submit_local(make_nonce(2), make_team_payload(rnd, 2, 2, 2ULL)).has_value());
    fast_ex.tick();
    // Count PEER_LEFT messages sent to healthy client 1 during rnd.
    fast_wire.host_end.sent.clear();
    slow_wire.host_end.inbox.push_back(session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                                                       session::encode_commit({.round = rnd, .hash = p2_hash})));
    host.service();
    host_ex.tick();
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);
    CHECK_FALSE(host.present(2));

    for (int step = 0; step < 20 && (host_ex.phase() != session::RoundPhase::COMPLETE ||
                                     fast_ex.phase() != session::RoundPhase::COMPLETE);
         ++step) {
        fast.service();
        fast_ex.tick();
        host.service();
        host_ex.tick();
    }
    REQUIRE(host_ex.phase() == session::RoundPhase::COMPLETE);
    REQUIRE(fast_ex.phase() == session::RoundPhase::COMPLETE);
    std::size_t peer_left_count = 0;
    for (const auto& bytes : fast_wire.host_end.sent) {
        const auto header = session::read_header(bytes);
        if (header && header->type == session::PacketType::ROUND) {
            const auto msg = session::decode_round_message(std::span(bytes).subspan(session::HEADER_SIZE), 3);
            if (msg && std::holds_alternative<session::PeerLeftMessage>(*msg)) {
                ++peer_left_count;
            }
        }
    }
    CHECK(peer_left_count == 1);
    CHECK(host_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}});
    CHECK(fast_ex.result() == host_ex.result());
}

TEST_CASE("three-peer client broadcast storage drains to zero across rounds", "[round][exchange]") {
    Mesh mesh(3);
    for (std::uint32_t rnd = 0; rnd < 3; ++rnd) {
        mesh.start_all(rnd);
        for (std::size_t slot = 0; slot < 3; ++slot) {
            REQUIRE(mesh.exchanges[slot]
                        ->submit_local(make_nonce(static_cast<std::uint8_t>(std::size_t{rnd} * 10 + slot)),
                                       make_team_payload(rnd, static_cast<std::uint8_t>(slot + 1), 10, 1ULL << slot))
                        .has_value());
        }
        mesh.pump(16);
        REQUIRE(mesh.all_complete());
        for (const auto& ex : mesh.exchanges) {
            CHECK(ex->broadcast_size() == 0);
            CHECK(ex->pending_outbound() == 0);
        }
    }
}

TEST_CASE("client catches up across eight future reveals of nearly the longest size from the same sender",
          "[round][exchange]") {
    Wire wire;
    session::Session client(session::Setup::make({.peers = 2,
                                                  .local = 1,
                                                  .logic_version = WORMHEAD_VERSION,
                                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                 {&wire.client_end})
                                .value());
    session::RoundExchange ex(client);
    ex.start_round(0);

    // Legal payloads of exactly that size in all ROUND_FUTURE_WINDOW rounds.
    std::vector<session::RoundPayload> payloads;
    std::size_t total_wire_bytes = 0;
    for (std::uint32_t rnd = 1; rnd <= session::ROUND_FUTURE_WINDOW; ++rnd) {
        auto payload = make_near_limit(rnd, 1);
        const auto bytes = session::encode_round_payload(payload, {.expected_round = rnd, .sender_slot = 0}).value();
        REQUIRE(bytes.size() == NEAR_LIMIT);
        const auto nonce = make_nonce(static_cast<std::uint8_t>(rnd));
        const auto chunks = session::chunk_round_reveal(rnd, nonce, bytes).value();
        for (const auto& chunk : chunks) {
            total_wire_bytes += chunk.size();
        }

        const auto hash = session::round_commit_hash(rnd, 0, nonce, bytes);
        wire.client_end.inbox.push_back(session::packet(
            {.slot = 0, .type = session::PacketType::ROUND, .value = 0},
            session::encode_close_list({.round = rnd, .entries = {{.peer = 0, .hash = hash}}}, 2).value()));
        for (const auto& chunk : chunks) {
            wire.client_end.inbox.push_back(
                session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, chunk));
        }

        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                            session::encode_round_final({.round = rnd, .verified = {0}, .left = {}}, 2).value()));
        payloads.push_back(std::move(payload));
    }

    REQUIRE(total_wire_bytes > session::ROUND_FUTURE_WINDOW * session::ROUND_MAX_PAYLOAD_SIZE);

    // Drain every message of rounds 1..8 into future_inbound simultaneously
    // while the client exchange is still on round 0.
    for (int step = 0; step < 1200 && (!wire.client_end.inbox.empty() || !client.round_inbound(0).empty()); ++step) {
        client.service();
        ex.tick();
    }
    REQUIRE(wire.client_end.inbox.empty());
    REQUIRE(client.round_inbound(0).empty());
    REQUIRE(ex.round() == 0);
    REQUIRE(ex.phase() == session::RoundPhase::COMMITTING);

    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_close_list({.round = 0, .entries = {}}, 2).value()));
    wire.client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0},
                        session::encode_round_final({.round = 0, .verified = {}, .left = {}}, 2).value()));
    for (int step = 0; step < 10 && ex.phase() == session::RoundPhase::COMMITTING; ++step) {
        client.service();
        ex.tick();
    }
    REQUIRE(ex.phase() == session::RoundPhase::COMPLETE);

    for (std::uint32_t rnd = 1; rnd <= session::ROUND_FUTURE_WINDOW; ++rnd) {
        ex.start_round(rnd);
        for (int step = 0; step < 240 && ex.phase() != session::RoundPhase::COMPLETE; ++step) {
            client.service();
            ex.tick();
        }
        REQUIRE(ex.phase() == session::RoundPhase::COMPLETE);
        REQUIRE(ex.result().verified.size() == 1);
        CHECK(ex.result().verified[0].payload == payloads.at(rnd - 1));
    }
}

TEST_CASE("close_round consumes commits already queued in Session::round_inbound before tick", "[round][exchange]") {
    Wire wire;
    session::Session host(session::Setup::make({.peers = 2,
                                                .local = 0,
                                                .logic_version = WORMHEAD_VERSION,
                                                .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                               {&wire.host_end})
                              .value());
    session::RoundExchange host_ex(host);
    host_ex.start_round(0);
    REQUIRE(host_ex.submit_local(make_nonce(1), {.round = 0, .teams = {}}).has_value());

    const auto guest_bytes =
        session::encode_round_payload({.round = 0, .teams = {}}, {.expected_round = 0, .sender_slot = 1}).value();
    const auto guest_nonce = make_nonce(2);
    const auto guest_hash = session::round_commit_hash(0, 1, guest_nonce, guest_bytes);
    wire.host_end.inbox.push_back(session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0},
                                                  session::encode_commit({.round = 0, .hash = guest_hash})));
    REQUIRE(host.poll_round_now());
    REQUIRE_FALSE(host.round_inbound(1).empty());

    // Call close_round() without an intervening tick() and inspect the
    // CLOSE_LIST emitted to peer 1.
    REQUIRE(host_ex.close_round());
    REQUIRE(host_ex.phase() == session::RoundPhase::REVEALING);
    host_ex.flush_outbound();
    REQUIRE_FALSE(wire.client_end.inbox.empty());
    const auto& sent = wire.client_end.inbox.front();
    REQUIRE(sent.has_value());
    const auto decoded = session::decode_round_message(std::span(*sent).subspan(session::HEADER_SIZE), 2);
    REQUIRE(decoded.has_value());
    const auto* close_list = std::get_if<session::CloseListMessage>(&*decoded);
    REQUIRE(close_list != nullptr);
    REQUIRE(close_list->entries.size() == 2);
    CHECK(close_list->entries[0].peer == 0);
    CHECK(close_list->entries[1].peer == 1);
    CHECK(close_list->entries[1].hash == guest_hash);
}

namespace {

// How WORMHEAD plays online: a player's recording is waited for as long as it
// moves.
session::RoundExchangeOptions patient_options() {
    session::RoundExchangeOptions options = three_peer_options();
    options.stall_ticks = 20;
    options.first_progress_ticks = 60;
    options.closing_grace_ticks = 5;
    options.host_silence_ticks = 100;
    options.progress_interval_ticks = 4;
    return options;
}

void submit(Mesh& mesh, std::size_t slot, std::uint32_t round = 0, std::uint32_t start_checksum = 0) {
    REQUIRE(mesh.exchanges[slot]
                ->submit_local(make_nonce(static_cast<std::uint8_t>(slot + 1)),
                               make_team_payload(round, static_cast<std::uint8_t>(slot + 1), 5, 1ULL << slot),
                               start_checksum)
                .has_value());
}

}  // namespace

TEST_CASE("a client gives a loading host time to begin but eventually leaves", "[round][exchange]") {
    auto options = patient_options();
    options.host_startup_ticks = 2 * options.host_silence_ticks;
    Mesh mesh(2, options);
    mesh.start_all(0);
    submit(mesh, 1);
    auto& client = *mesh.exchanges[1];
    for (std::uint32_t tick = 1; tick < options.host_startup_ticks; ++tick) {
        client.tick();
    }
    REQUIRE(client.phase() == session::RoundPhase::COMMITTING);

    SECTION("the host stays silent with its connection open") {
        client.tick();
        CHECK(client.phase() == session::RoundPhase::HOST_LOST);
    }
    SECTION("the first heartbeat starts the ordinary silence timer") {
        mesh.exchanges[0]->tick(options.progress_interval_ticks);
        mesh.sessions[1]->service();
        client.tick();
        REQUIRE(client.phase() != session::RoundPhase::HOST_LOST);
        for (std::uint32_t tick = 1; tick < options.host_silence_ticks; ++tick) {
            client.tick();
        }
        CHECK(client.phase() == session::RoundPhase::HOST_LOST);
    }
}

TEST_CASE("a peer owes the host its recording even while it sends progress", "[round][exchange]") {
    auto options = patient_options();
    options.reveal_timeout_ticks = 10;
    options.reveal_limit_ticks = 30;
    Mesh mesh(3, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    const auto recording = make_team_payload(0, 2, 200, 0, 200);
    REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), recording));
    mesh.exchanges[1]->tick();
    mesh.exchanges[2]->tick();
    mesh.step();
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);

    // Peer 1 never reads the list. Send its messages one at a time.
    const auto step = [&] {
        mesh.wires[0].client_end.inbox.clear();
        mesh.exchanges[1]->note_progress();
        mesh.step();
    };
    SECTION("only progress arrives") {
        for (std::uint32_t tick = 0; tick < options.reveal_timeout_ticks; ++tick) {
            step();
        }
    }
    SECTION("new chunks keep coming within the inactivity timeout") {
        const auto bytes = session::encode_round_payload(recording, {}).value();
        const auto chunks = session::chunk_round_reveal(0, make_nonce(2), bytes).value();
        constexpr std::size_t INTERVAL = 6;
        for (std::size_t tick = 0; tick < options.reveal_limit_ticks; ++tick) {
            REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
            if (tick % INTERVAL == 0) {
                mesh.wires[0].host_end.inbox.push_back(session::packet(
                    {.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunks.at(tick / INTERVAL)));
            }
            step();
        }
    }
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
    CHECK(mesh.exchanges[0]->result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
    mesh.pump(4);
    CHECK(mesh.exchanges[2]->phase() == session::RoundPhase::COMPLETE);
}

TEST_CASE("a round stays open while the player it waits for still plays", "[round][exchange]") {
    Mesh mesh(3, patient_options());
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    for (int step = 0; step < 500; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
        REQUIRE_FALSE(mesh.exchanges[1]->closing());
    }

    submit(mesh, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[2]->result().verified.size() == 3);
}

TEST_CASE("a player who stands still is told that the round closes and commits what it has", "[round][exchange]") {
    Mesh mesh(3, patient_options());
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    mesh.exchanges[1]->note_progress();
    int waited = 0;
    for (; waited < 100 && !mesh.exchanges[1]->closing(); ++waited) {
        mesh.step();
    }

    // The wait, the message's own way and the last progress notice.
    CHECK(waited >= 20);
    CHECK(waited <= 30);
    CHECK(mesh.exchanges[0]->closing());
    CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
    submit(mesh, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.size() == 3);
    CHECK_FALSE(mesh.exchanges[1]->closing());

    // One that doesn't answer in the grace plays the round without input, and
    // is still in the match.
    mesh.start_all(1);
    submit(mesh, 0, 1);
    submit(mesh, 2, 1);
    mesh.pump(45);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[1]->result().verified.size() == 2);
    CHECK(mesh.exchanges[1]->result().left_peers.empty());
    CHECK(mesh.sessions[0]->playing(1));
}

TEST_CASE("a player who moves again before the round closes plays the turn on", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.closing_grace_ticks = 40;
    options.commit_timeout_ticks = 300;
    Mesh mesh(3, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    for (int step = 0; step < 8; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
    }

    // Stopped altogether, it neither reads nor sends.
    const auto stop = [&mesh](int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
                mesh.sessions[slot]->service();
                mesh.exchanges[slot]->tick();
            }
        }
    };
    stop(45);
    REQUIRE(mesh.exchanges[0]->closing());
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);

    // It reads the announcement as it goes on.
    mesh.sessions[1]->service();
    mesh.exchanges[1]->tick(45);
    CHECK_FALSE(mesh.exchanges[1]->closing());
    for (int step = 0; step < 100; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
        REQUIRE_FALSE(mesh.exchanges[1]->closing());
    }

    CHECK_FALSE(mesh.exchanges[0]->closing());
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);

    // Only the one waited for takes the announcement back, not the host's own
    // match.
    stop(45);
    REQUIRE(mesh.exchanges[0]->closing());
    mesh.exchanges[0]->note_progress();
    CHECK(mesh.exchanges[0]->closing());
    submit(mesh, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.size() == 3);

    // The round's longest time is not taken back.
    mesh.start_all(1);
    submit(mesh, 0, 1);
    submit(mesh, 2, 1);
    int waited = 0;
    for (; waited < 400 && !mesh.exchanges[1]->closing(); ++waited) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
    }

    CHECK(waited >= 300);
    CHECK(waited <= 310);
    submit(mesh, 1, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.size() == 3);
}

TEST_CASE("the round's longest time gives a player who stands still no longer", "[round][exchange]") {
    const auto closes_after = [](std::uint32_t commit_timeout_ticks) {
        session::RoundExchangeOptions options = patient_options();
        options.closing_grace_ticks = 40;
        options.commit_timeout_ticks = commit_timeout_ticks;
        Mesh mesh(3, options);
        mesh.start_all(0);
        submit(mesh, 0);
        submit(mesh, 2);
        int waited = 0;
        for (; waited < 400 && mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING; ++waited) {
            for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
                mesh.sessions[slot]->service();
                mesh.exchanges[slot]->tick();
            }
        }

        return waited;
    };
    const int without = closes_after(1000);
    // Not heard yet, for sixty ticks and the grace.
    CHECK(without >= 100);
    CHECK(without <= 105);
    CHECK(closes_after(80) == without);
}

TEST_CASE("a player still in the last round isn't told that the next one closes", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.closing_grace_ticks = 40;
    Mesh mesh(3, options);
    mesh.start_all(0);
    for (const std::size_t slot : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        submit(mesh, slot);
    }

    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    mesh.exchanges[1]->note_progress();
    mesh.pump(4);
    for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
        mesh.exchanges[slot]->start_round(1);
        submit(mesh, slot, 1);
    }

    // It stands still in the play-out until the host says that the round closes.
    mesh.pump(35);
    REQUIRE(mesh.exchanges[0]->closing());
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
    mesh.exchanges[1]->start_round(1);
    for (int step = 0; step < 100; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
        REQUIRE_FALSE(mesh.exchanges[1]->closing());
    }

    submit(mesh, 1, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[2]->result().verified.size() == 3);
}

TEST_CASE("a player still in the last round is told that the next one's time is over", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.closing_grace_ticks = 40;
    options.commit_timeout_ticks = 100;
    Mesh mesh(3, options);
    mesh.start_all(0);
    for (const std::size_t slot : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        submit(mesh, slot);
    }

    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
        mesh.exchanges[slot]->start_round(1);
        submit(mesh, slot, 1);
    }

    // Its play-out takes longer than the others may be kept waiting.
    for (int step = 0; step < 110; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
    }

    REQUIRE(mesh.exchanges[0]->closing());
    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
    mesh.exchanges[1]->start_round(1);
    mesh.exchanges[1]->note_progress();
    mesh.step();
    CHECK(mesh.exchanges[1]->closing());
    submit(mesh, 1, 1);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.size() == 3);
}

TEST_CASE("a player left out for standing still is waited for again only once heard", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.closing_grace_ticks = 40;
    Mesh mesh(3, options);
    mesh.start_all(0);
    mesh.exchanges[1]->note_progress();
    mesh.pump(4);

    // It stops altogether for three rounds: how long each takes the others.
    std::vector<int> waited;
    for (std::uint32_t round = 0; round < 3; ++round) {
        for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
            if (round > 0) {
                mesh.exchanges[slot]->start_round(round);
            }
            submit(mesh, slot, round);
        }

        int ticks = 0;
        for (; ticks < 200 && mesh.exchanges[2]->phase() != session::RoundPhase::COMPLETE; ++ticks) {
            for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
                mesh.sessions[slot]->service();
                mesh.exchanges[slot]->tick();
            }
        }

        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().verified.size() == 2);
        CHECK(mesh.exchanges[0]->result().left_peers.empty());
        waited.push_back(ticks);
    }

    // The wait and the grace once, and then nothing.
    CHECK(waited.at(0) >= 55);
    CHECK(waited.at(0) <= 70);
    CHECK(waited.at(1) <= 10);
    CHECK(waited.at(2) <= 10);

    // It moves again as the others play the next round, and catches up.
    for (const std::size_t slot : {std::size_t{0}, std::size_t{2}}) {
        mesh.exchanges[slot]->start_round(3);
    }
    for (std::uint32_t round = 0; round < 3; ++round) {
        if (round > 0) {
            mesh.exchanges[1]->start_round(round);
        }
        for (int step = 0; step < 8; ++step) {
            mesh.exchanges[1]->note_progress();
            mesh.step();
        }
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[1]->result().verified.size() == 2);
    }

    // Its next turn is waited for as anybody's, and so is its next stop.
    submit(mesh, 0, 3);
    submit(mesh, 2, 3);
    mesh.exchanges[1]->start_round(3);
    for (int step = 0; step < 100; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
    }

    REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
    mesh.pump(30);
    CHECK(mesh.exchanges[0]->closing());
    CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::COMMITTING);
    submit(mesh, 1, 3);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[2]->result().verified.size() == 3);
}

TEST_CASE("the longest start of a recording that the round takes can be committed", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    const session::RoundPayload whole = make_team_payload(0, 2, 200, 0, 200);
    Mesh roomy(3, options);
    roomy.start_all(0);
    CHECK(roomy.exchanges[1]->longest_payload(whole).value() == whole);

    options.max_payload_bytes = 400;
    Mesh mesh(3, options);
    mesh.start_all(0);
    CHECK(mesh.exchanges[1]->submit_local(make_nonce(2), whole).error() == session::RoundError::PAYLOAD_TOO_LARGE);
    const session::RoundPayload start = mesh.exchanges[1]->longest_payload(whole).value();
    CHECK(start.teams.at(0).frame_count > 0);
    CHECK(start.teams.at(0).frame_count < 200);
    submit(mesh, 0);
    submit(mesh, 2);
    REQUIRE(mesh.exchanges[1]->submit_local(make_nonce(2), start).has_value());
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.at(1).payload == start);
}

TEST_CASE("a peer not heard yet has longer to begin", "[round][exchange]") {
    Mesh mesh(3, patient_options());
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    mesh.pump(55);
    CHECK_FALSE(mesh.exchanges[0]->closing());
    mesh.pump(10);
    CHECK((mesh.exchanges[0]->closing() || mesh.exchanges[0]->phase() != session::RoundPhase::COMMITTING));
    mesh.pump(20);
    CHECK(mesh.all_complete());
}

TEST_CASE("a round closes at its limit however busy its players are", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.commit_timeout_ticks = 50;
    Mesh mesh(3, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    for (int step = 0; step < 80; ++step) {
        mesh.exchanges[1]->note_progress();
        mesh.step();
    }

    REQUIRE(mesh.all_complete());
    CHECK(mesh.exchanges[0]->result().verified.size() == 2);
}

TEST_CASE("the host's own long pause is not counted against the others", "[round][exchange]") {
    session::RoundExchangeOptions options = patient_options();
    options.stall_ticks = 2 * session::ROUND_MOST_STALL_TICKS_COUNTED;
    options.first_progress_ticks = 0;
    Mesh mesh(3, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 2);
    mesh.sessions[0]->service();
    mesh.exchanges[0]->tick(10000);
    CHECK_FALSE(mesh.exchanges[0]->closing());
    mesh.exchanges[0]->tick(10000);
    CHECK(mesh.exchanges[0]->closing());
}

TEST_CASE("a client gives a silent host up, but not one that only waits", "[round][exchange]") {
    Mesh mesh(2, patient_options());
    mesh.start_all(0);
    mesh.pump(300);
    REQUIRE(mesh.exchanges[1]->phase() != session::RoundPhase::HOST_LOST);
    int waited = 0;
    for (; waited < 200 && mesh.exchanges[1]->phase() != session::RoundPhase::HOST_LOST; ++waited) {
        mesh.sessions[1]->service();
        mesh.exchanges[1]->tick();
    }

    CHECK(waited >= 95);
    CHECK(waited <= 105);
}

TEST_CASE("a host that falls silent during a play-out is given up on no later for the next round",
          "[round][exchange]") {
    const session::RoundExchangeOptions options = patient_options();
    constexpr std::uint32_t PLAY_OUT_TICKS = 60;
    Mesh mesh(2, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 1);
    mesh.pump(50);
    REQUIRE(mesh.all_complete());
    auto& client = *mesh.exchanges[1];
    std::uint32_t silent = 0;
    const auto tick_client = [&] {
        mesh.sessions[1]->service();
        client.tick();
        ++silent;
    };

    SECTION("nothing of the next round had come") {}
    SECTION("the next round's list had come, and is read as that round opens") {
        const std::vector<std::uint8_t> list = session::encode_close_list({.round = 1, .entries = {}}, 2).value();
        mesh.wires[0].client_end.inbox.emplace_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, list));
    }

    // The host stops, its connection open.
    while (silent < PLAY_OUT_TICKS) {
        tick_client();
    }

    client.start_round(1);
    while (silent < 2 * options.host_silence_ticks && client.phase() != session::RoundPhase::HOST_LOST) {
        tick_client();
    }

    CHECK(client.phase() == session::RoundPhase::HOST_LOST);
    CHECK(silent >= options.host_silence_ticks - options.progress_interval_ticks);
    CHECK(silent <= options.host_silence_ticks + options.progress_interval_ticks);
}

TEST_CASE("a host still in its play-out is heard by a client already in the next round", "[round][exchange]") {
    const session::RoundExchangeOptions options = patient_options();
    Mesh mesh(2, options);
    mesh.start_all(0);
    submit(mesh, 0);
    submit(mesh, 1);
    mesh.pump(50);
    REQUIRE(mesh.all_complete());
    mesh.exchanges[1]->start_round(1);
    submit(mesh, 1, 1);
    mesh.pump(std::size_t{3} * options.host_silence_ticks);
    CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
    CHECK(mesh.exchanges[1]->phase() == session::RoundPhase::COMMITTING);

    // The host's round opens, and goes on as any other.
    mesh.exchanges[0]->start_round(1);
    submit(mesh, 0, 1);
    mesh.pump(50);
    CHECK(mesh.all_complete());
}

TEST_CASE("a host that only hands on another player's recording is heard", "[round][exchange]") {
    const session::RoundExchangeOptions options = patient_options();
    const std::uint32_t chunk_every = options.host_silence_ticks - 10;
    const auto bytes = session::encode_round_payload(make_team_payload(0, 3, 200, 0, 200), {}).value();
    const auto nonce = make_nonce(3);
    const auto chunks = session::chunk_round_reveal(0, nonce, bytes).value();
    REQUIRE(chunks.size() > 3);
    Mesh mesh(3, options);
    mesh.exchanges[1]->start_round(0);
    const auto from_host = [&](std::uint8_t sender, std::span<const std::uint8_t> message) {
        mesh.wires[0].client_end.inbox.emplace_back(
            session::packet({.slot = sender, .type = session::PacketType::ROUND, .value = 0}, message));
    };
    from_host(0, session::encode_progress({.round = 0}));
    from_host(
        0, session::encode_close_list(
               {.round = 0,
                .entries = {{.peer = 2, .start_checksum = 0, .hash = session::round_commit_hash(0, 2, nonce, bytes)}}},
               3)
               .value());
    for (std::size_t chunk = 0; chunk < 3; ++chunk) {
        for (std::uint32_t tick = 0; tick < chunk_every; ++tick) {
            mesh.sessions[1]->service();
            mesh.exchanges[1]->tick();
        }

        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::REVEALING);
        from_host(2, chunks.at(chunk));
    }
}

TEST_CASE("every peer hears what each match was as the round began", "[round][exchange]") {
    Mesh mesh(3, patient_options());
    mesh.start_all(0);
    submit(mesh, 0, 0, 0xAAAAAAAAU);
    submit(mesh, 1, 0, 0xBBBBBBBBU);
    submit(mesh, 2, 0, 0xAAAAAAAAU);
    mesh.pump(12);
    REQUIRE(mesh.all_complete());
    for (const auto& exchange : mesh.exchanges) {
        const session::RoundResult result = exchange->result();
        REQUIRE(result.accepted.size() == 3);
        CHECK(result.accepted[0].start_checksum == 0xAAAAAAAAU);
        CHECK(result.accepted[1].start_checksum == 0xBBBBBBBBU);
        CHECK(result.accepted[2].start_checksum == 0xAAAAAAAAU);
    }
}

TEST_CASE("a peer of another wire version is refused, not misread", "[round][exchange]") {
    const auto tell = [](Mesh& mesh, std::vector<std::uint8_t> bytes) {
        bytes[0] = session::ROUND_WIRE_VERSION - 1;
        mesh.wires[1].host_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, bytes));
    };
    const auto commit = session::encode_commit({.round = 0, .start_checksum = 0, .hash = make_hash(1)});

    SECTION("before the round closes") {
        Mesh mesh(3, patient_options());
        mesh.start_all(0);
        submit(mesh, 0);
        submit(mesh, 1);
        tell(mesh, commit);
        tell(mesh, commit);
        mesh.pump(12);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::OTHER_VERSION}});
        CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
        CHECK_FALSE(mesh.sessions[0]->playing(2));
    }

    SECTION("while its reveal is waited for") {
        Mesh mesh(3, patient_options());
        mesh.start_all(0);
        submit(mesh, 0);
        submit(mesh, 1);
        mesh.wires[1].host_end.inbox.push_back(
            session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0}, commit));
        mesh.exchanges[1]->tick();
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
        tell(mesh, commit);
        mesh.pump(12);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[0]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::OTHER_VERSION}});
        // Its later messages change nothing.
        tell(mesh, commit);
        mesh.pump(2);
        CHECK(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
    }

    SECTION("once it has committed, or the round is over") {
        Mesh mesh(3, patient_options());
        mesh.start_all(0);
        submit(mesh, 2);
        mesh.exchanges[2]->tick();
        tell(mesh, commit);
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        CHECK(mesh.sessions[0]->playing(2));
        submit(mesh, 0);
        submit(mesh, 1);
        mesh.pump(12);
        REQUIRE(mesh.all_complete());
        tell(mesh, commit);
        mesh.pump(2);
        CHECK(mesh.sessions[0]->playing(2));
        CHECK(mesh.exchanges[0]->result().accepted.size() == 3);
    }

    SECTION("after the others were told that it is gone") {
        Mesh mesh(3, patient_options());
        mesh.start_all(0);
        submit(mesh, 0);
        submit(mesh, 1);
        // Its connection is lost, but what it had sent still comes in.
        REQUIRE(mesh.sessions[0]->set_peer_state(2, session::LeaveReason::CONNECTION_LOST));
        mesh.exchanges[1]->tick();
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::REVEALING);
        mesh.pump(4);
        REQUIRE(mesh.exchanges[0]->phase() == session::RoundPhase::COMPLETE);
        const std::vector<session::RoundFault> gone{{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}};
        CHECK(mesh.exchanges[0]->result().left_peers == gone);

        mesh.exchanges[0]->start_round(1);
        mesh.exchanges[1]->start_round(1);
        REQUIRE(mesh.sessions[0]->present(2));
        tell(mesh, commit);
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        CHECK(mesh.wires[1].host_end.inbox.empty());
        submit(mesh, 0, 1);
        submit(mesh, 1, 1);
        mesh.pump(12);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[1]->result().verified.size() == 2);
        CHECK(mesh.exchanges[1]->result() == mesh.exchanges[0]->result());
    }

    SECTION("with as many messages of later rounds waiting as the host keeps") {
        Mesh mesh(3, patient_options());
        mesh.start_all(0);
        const auto later = session::packet({.slot = 2, .type = session::PacketType::ROUND, .value = 0},
                                           session::encode_commit({.round = 1, .hash = make_hash(9)}));
        auto& inbox = mesh.wires[1].host_end.inbox;
        for (std::size_t count = 0; count < session::ROUND_MAX_FUTURE_MESSAGES_PER_PEER; ++count) {
            inbox.push_back(later);
        }

        while (!inbox.empty()) {
            mesh.sessions[0]->service();
            mesh.exchanges[0]->tick();
        }

        REQUIRE(mesh.sessions[0]->playing(2));
        tell(mesh, commit);
        inbox.push_back(later);
        mesh.sessions[0]->service();
        mesh.exchanges[0]->tick();
        CHECK(inbox.empty());
        CHECK_FALSE(mesh.sessions[0]->playing(2));
        submit(mesh, 0);
        submit(mesh, 1);
        mesh.pump(12);
        REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::COMPLETE);
        CHECK(mesh.exchanges[1]->result().left_peers ==
              std::vector<session::RoundFault>{{.peer = 2, .fault = session::RoundPeerFault::OTHER_VERSION}});
    }
}

TEST_CASE("a client whose longest recordings pile up unsent gives the match up", "[round][exchange]") {
    Wire wire;
    session::Session client(session::Setup::make({.peers = 2,
                                                  .local = 1,
                                                  .logic_version = WORMHEAD_VERSION,
                                                  .peer_versions = {WORMHEAD_VERSION, WORMHEAD_VERSION}},
                                                 {&wire.client_end})
                                .value());
    session::RoundExchange exchange(client);
    client.set_round_backlog_timeout(0);
    wire.client_end.backlog = 4096;
    const auto from_host = [&](const std::vector<std::uint8_t>& body) {
        wire.client_end.inbox.push_back(
            session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, body));
        client.service();
        exchange.tick();
    };

    for (std::uint32_t rnd = 0; rnd < 3; ++rnd) {
        REQUIRE(exchange.phase() != session::RoundPhase::HOST_LOST);
        exchange.start_round(rnd);
        const auto payload = make_near_limit(rnd, 1);
        const auto nonce = make_nonce(1);
        REQUIRE(exchange.submit_local(nonce, payload).has_value());
        const auto bytes = session::encode_round_payload(payload, {.expected_round = rnd, .sender_slot = 1}).value();
        const auto hash = session::round_commit_hash(rnd, 1, nonce, bytes);
        from_host(session::encode_close_list({.round = rnd, .entries = {{.peer = 1, .hash = hash}}}, 2).value());
        from_host(session::encode_round_final({.round = rnd, .verified = {1}, .left = {}}, 2).value());
    }

    CHECK(exchange.phase() == session::RoundPhase::HOST_LOST);
}

TEST_CASE("only the host closes a round", "[round][exchange]") {
    const auto closing = session::encode_closing({.round = 0});
    Mesh mesh(3, patient_options());
    mesh.start_all(0);
    mesh.wires[0].host_end.inbox.push_back(
        session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, closing));
    mesh.step();
    CHECK_FALSE(mesh.exchanges[0]->closing());

    // The host has nothing left to close once the reveals have begun.
    submit(mesh, 0);
    submit(mesh, 1);
    submit(mesh, 2);
    mesh.exchanges[1]->tick();
    mesh.exchanges[2]->tick();
    mesh.sessions[0]->service();
    mesh.exchanges[0]->tick();
    mesh.sessions[1]->service();
    mesh.exchanges[1]->tick();
    REQUIRE(mesh.exchanges[1]->phase() == session::RoundPhase::REVEALING);
    mesh.wires[0].client_end.inbox.push_back(
        session::packet({.slot = 0, .type = session::PacketType::ROUND, .value = 0}, closing));
    mesh.sessions[1]->service();
    mesh.exchanges[1]->tick();
    CHECK(mesh.exchanges[1]->phase() == session::RoundPhase::HOST_LOST);
}
