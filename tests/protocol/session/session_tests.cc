// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session::Session: WA.exe's in-game session played over
// scripted links and over wires joining a host to its clients, section by
// section of docs/formats/protocol/session.md.
#include <wh/protocol/lzss.hh>
#include <wh/protocol/session/packet.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/session/stream_link.hh>

#include <support/bytes_text.hh>
#include <support/session_links.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace session = wh::protocol::session;
namespace commands = wh::protocol::commands;
namespace lzss = wh::protocol::lzss;
using session::LeaveReason;
using session::PeerStatus;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;
using wh::protocol::test::ScriptedLink;
using wh::protocol::test::Wire;

namespace {

constexpr std::int32_t VERSION = 500;

session::Setup setup(std::size_t peers, std::size_t local, std::vector<session::Link*> links,
                     std::int32_t peer_version = VERSION) {
    return session::Setup::make({.peers = peers,
                                 .local = local,
                                 .logic_version = VERSION,
                                 .peer_versions = std::vector<std::int32_t>(peers, peer_version)},
                                std::move(links))
        .value();
}

commands::Command command(commands::Id id, std::initializer_list<std::int32_t> words = {}) {
    commands::Command made;
    made.id = id;
    std::size_t index = 0;

    for (const std::int32_t word : words) {
        made.payload.set_word(index++, word);
    }

    made.payload_size = static_cast<std::uint32_t>(words.size() * 4);
    return made;
}

// A data packet from `slot` carrying `frame` (uncompressed command bytes).
Bytes data_packet(std::uint8_t slot, std::uint32_t sequence, const Bytes& frame) {
    return session::packet({.slot = slot, .type = session::PacketType::DATA, .value = sequence}, lzss::compress(frame));
}

Bytes control_packet(std::uint8_t slot, session::PacketType type, std::uint32_t value) {
    return session::packet({.slot = slot, .type = type, .value = value}, {});
}

// The inbound queue's blocks as {id, payload}.
struct Block {
    std::uint32_t id = 0;
    Bytes payload;

    friend bool operator==(const Block&, const Block&) = default;
};

std::vector<Block> blocks(const session::Session& from, std::size_t peer) {
    std::vector<Block> found;
    const session::BlockQueue& queue = from.inbound(peer);
    for (std::size_t index = 0; index < queue.count(); ++index) {
        const auto command = session::inbound_command(queue.block(index));
        found.push_back({command.id, Bytes(command.payload.begin(), command.payload.end())});
    }

    return found;
}

void service(session::Session& machine, int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
        machine.service();
    }
}

Bytes words(std::initializer_list<std::uint32_t> values) {
    Bytes bytes;

    for (const std::uint32_t value : values) {
        for (int shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }

    return bytes;
}

}  // namespace

TEST_CASE("a session's setup is checked", "[session]") {
    ScriptedLink link;
    using session::SetupError;
    const auto make = [&](std::size_t peers, std::size_t local, std::size_t versions,
                          std::vector<session::Link*> links) {
        return session::Setup::make({.peers = peers,
                                     .local = local,
                                     .logic_version = VERSION,
                                     .peer_versions = std::vector<std::int32_t>(versions, VERSION)},
                                    std::move(links));
    };
    CHECK(make(0, 0, 0, {}).error() == SetupError::NO_PEERS);
    CHECK(make(14, 0, 14, {}).error() == SetupError::NO_PEERS);
    CHECK(make(2, 2, 2, {&link}).error() == SetupError::LOCAL_OUT_OF_RANGE);
    CHECK(make(2, 0, 1, {&link}).error() == SetupError::VERSIONS_MISMATCH);
    CHECK(make(3, 0, 3, {&link}).error() == SetupError::LINKS_MISMATCH);
    CHECK(make(3, 1, 3, {&link, &link}).error() == SetupError::LINKS_MISMATCH);
    CHECK(make(2, 1, 2, {nullptr}).error() == SetupError::NULL_LINK);
    CHECK(make(1, 0, 1, {}).has_value());
}

TEST_CASE("a session puts its links on the game channel while it lasts", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    {
        const session::Session host(setup(3, 0, {&first, &second}));
        CHECK(first.channel == wh::protocol::framing::Channel::GAME);
        CHECK(second.channel == wh::protocol::framing::Channel::GAME);
        CHECK(host.host());
        CHECK(host.peers() == 3);
        CHECK(host.local() == 0);
        CHECK(host.logic_version() == VERSION);

        for (std::size_t peer = 0; peer < session::MAX_PEERS; ++peer) {
            CHECK(host.status(peer) == (peer < 3 ? PeerStatus::PLAYING : PeerStatus::LEAVING));
        }

        CHECK(host.acknowledged(2));
        CHECK(host.next_sequence() == 1);
        CHECK(host.expected_sequence(1) == 1);
        CHECK(host.mask() == 0xFFFFFFFF);
        CHECK(host.barrier_phase() == session::BarrierPhase::IDLE);
        CHECK(host.barrier_sequence() == 0);
        CHECK(host.drain_countdown() == 100);
        CHECK(host.leaving_countdown(1) == 0);
        CHECK(host.leaving_reason(1) == session::LeaveReason{});  // none kept
        CHECK(host.outbound().empty());
    }

    CHECK(first.channel == wh::protocol::framing::Channel::LOBBY);
    CHECK(second.channel == wh::protocol::framing::Channel::LOBBY);
}

TEST_CASE("a client's frame reaches the host and, through it, the other client", "[session]") {
    Wire first;
    Wire second;
    session::Session host(setup(3, 0, {&first.host_end, &second.host_end}));
    session::Session client(setup(3, 1, {&first.client_end}));
    session::Session other(setup(3, 2, {&second.client_end}));

    std::deque<commands::Command> queue{command(commands::Id::START_CHECKSUM, {0x11223344}),
                                        command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    CHECK(queue.empty());
    CHECK(client.outbound_fill() == 1);
    CHECK(client.barrier_phase() == session::BarrierPhase::ARMED);

    // The countdown starts at 100: the 101st tick drains the queue.
    service(client, 100);
    CHECK(client.drain_countdown() == 0);
    CHECK(first.client_end.sent.empty());
    client.service();
    CHECK(client.drain_countdown() == 50);
    CHECK(client.outbound().empty());
    REQUIRE(first.client_end.sent.size() == 1);
    CHECK(first.client_end.sent[0] == data_packet(1, 1, hex("09 44 33 22 11 02")));
    CHECK(client.next_sequence() == 2);

    host.service();
    CHECK(first.host_end.capacities.front() == session::RECEIVE_CAPACITY);
    const std::vector<Block> expected{{9, words({0x11223344})}, {2, {}}};
    CHECK(blocks(host, 1) == expected);
    CHECK(host.expected_sequence(1) == 2);
    // The host passes the packet on unchanged and sends nothing back.
    REQUIRE(second.host_end.sent.size() == 1);
    CHECK(second.host_end.sent[0] == first.client_end.sent[0]);
    CHECK(first.host_end.sent.empty());

    other.service();
    CHECK(blocks(other, 1) == expected);
    CHECK(blocks(other, 0).empty());

    host.pop_inbound(1);
    CHECK(blocks(host, 1) == std::vector<Block>{{2, {}}});
}

TEST_CASE("the host's frames reach every client", "[session]") {
    Wire wire;
    session::Session host(setup(2, 0, {&wire.host_end}));
    session::Session client(setup(2, 1, {&wire.client_end}));
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(host.flush(queue));
    service(host, 101);
    client.service();
    CHECK(blocks(client, 0) == std::vector<Block>{{2, {}}});
}

TEST_CASE("a queue three quarters full drains at once, and a full one refuses the frame", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    const auto big_frame = [] {
        return std::deque<commands::Command>(session::FRAME_CAPACITY, command(commands::Id::FRAME_END));
    };

    for (int frame = 0; frame < 3; ++frame) {
        auto queue = big_frame();
        REQUIRE(client.flush(queue));
    }

    CHECK(client.outbound_fill() == 75);
    auto refused = big_frame();
    CHECK_FALSE(client.flush(refused));

    client.service();
    // Each packet joins what fits in 1,017 bytes: one frame here.
    CHECK(link.sent.size() == 3);
    CHECK(client.outbound().empty());
}

TEST_CASE("a drain the engine asks for sends at once and starts the countdown over", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    service(client, 30);
    CHECK(client.drain_countdown() == 70);
    client.drain_now();
    CHECK(link.sent.size() == 1);
    CHECK(client.outbound().empty());
    CHECK(client.drain_countdown() == 100);

    // A peer's backlog holds it; the countdown starts over all the same.
    queue = {command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    link.backlog = 3072;
    service(client, 10);
    client.drain_now();
    CHECK(link.sent.size() == 1);
    CHECK(client.drain_countdown() == 100);
}

TEST_CASE("a peer's backlog of three quarters holds the drain", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    link.backlog = 3072;
    CHECK(client.send_backlog(0) == 75);
    service(client, 101);
    CHECK(link.sent.empty());
    CHECK(client.drain_countdown() == 50);

    link.backlog = 3071;
    service(client, 51);
    CHECK(link.sent.size() == 1);
}

TEST_CASE("a backlog reads in percent of 4096 bytes", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    session::Session host(setup(3, 0, {&first, &second}));
    first.backlog = 40;
    second.backlog = 2048;
    CHECK(host.send_backlog(0) == 0);
    CHECK(host.send_backlog(1) == 1);
    CHECK(host.send_backlog(2) == 50);
    first.backlog = 0;
    CHECK(host.send_backlog(1) == 0);
    // Not present: nothing asked.
    REQUIRE(host.set_peer_state(2, LeaveReason::TIMED_OUT));
    CHECK(host.send_backlog(2) == 0);
}

TEST_CASE("a sequence gap is reported once, and the count goes on past it", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.inbox.emplace_back(data_packet(0, 5, hex("02")));
    link.inbox.emplace_back(data_packet(0, 6, hex("02")));
    client.service();
    CHECK(blocks(client, 0) == std::vector<Block>{{116, words({0, 4})}, {2, {}}, {2, {}}});
    CHECK(client.expected_sequence(0) == 7);
}

TEST_CASE("a body that does not decompress is passed on as command 110", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    // A match before the first byte decoded.
    const Bytes body = hex("FF");
    std::array<std::uint8_t, lzss::MAX_DECODED_SIZE> out{};
    REQUIRE_FALSE(lzss::decompress(body, out).has_value());
    link.inbox.emplace_back(session::packet({.slot = 0, .type = session::PacketType::DATA, .value = 1}, body));
    client.service();
    Bytes payload = words({0, 1});
    payload.insert(payload.end(), {0xFF, 0, 0, 0});
    CHECK(blocks(client, 0) == std::vector<Block>{{110, payload}});
}

TEST_CASE("an opcode the stream does not carry ends the decode as command 111", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.inbox.emplace_back(data_packet(0, 1, hex("02 00 02 02")));
    client.service();
    Bytes payload = words({0, 3});
    payload.insert(payload.end(), {0x00, 0x02, 0x02, 0});
    CHECK(blocks(client, 0) == std::vector<Block>{{2, {}}, {111, payload}});
}

TEST_CASE("a command cut short ends the decode", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.inbox.emplace_back(data_packet(0, 1, hex("02 09 01")));
    client.service();
    CHECK(blocks(client, 0) == std::vector<Block>{{2, {}}});
}

TEST_CASE("a chat text too long for the logic version becomes command 103", "[session]") {
    ScriptedLink link;
    auto options = session::SessionOptions{.peers = 2, .local = 1, .logic_version = 2, .peer_versions = {2, 2}};
    session::Session client(session::Setup::make(options, {&link}).value());
    Bytes frame = hex("0F 01 02");
    frame.insert(frame.end(), 300, 'a');
    frame.push_back(0);
    link.inbox.emplace_back(data_packet(0, 1, frame));
    client.service();
    const auto found = blocks(client, 0);
    REQUIRE(found.size() == 1);
    CHECK(found[0].id == 103);
    CHECK(found[0].payload.size() == ((8 + frame.size() + 3) & ~std::size_t{3}));
}

TEST_CASE("below version 121 a lost host is dropped at once", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}, 120));
    link.state = 0;
    client.service();
    CHECK(client.status(0) == PeerStatus::GONE);
    CHECK(client.leaving_countdown(0) == 0);
    CHECK(link.closed_with == std::vector{session::LeaveReason::CONNECTION_LOST});
    CHECK(blocks(client, 0) == std::vector<Block>{{109, words({0, 2})}, {109, words({0, 1})}});
}

TEST_CASE("a too long chat from a peer no longer playing is dropped", "[session]") {
    ScriptedLink link;
    auto options = session::SessionOptions{.peers = 2, .local = 0, .logic_version = 2, .peer_versions = {2, 2}};
    session::Session host(session::Setup::make(options, {&link}).value());
    REQUIRE(host.set_peer_state(1, LeaveReason::LEFT));
    REQUIRE(host.present(1));
    Bytes frame = hex("0F 01 02");
    frame.insert(frame.end(), 300, 'a');
    frame.push_back(0);
    link.inbox.emplace_back(data_packet(1, 1, frame));
    host.service();
    CHECK(blocks(host, 1) == std::vector<Block>{{109, words({1, 3})}});
}

TEST_CASE("a leaving host's data commands are dropped but its control commands kept", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.state = 0;
    client.service();
    REQUIRE(client.status(0) == PeerStatus::LEAVING);
    // The tick that saw it leave ran its countdown once already.
    CHECK(client.leaving_countdown(0) == 4);
    CHECK(client.leaving_reason(0) == session::LeaveReason::CONNECTION_LOST);
    client.pop_inbound(0);  // its command 109

    Bytes frame = hex("06 02");
    frame.insert(frame.end(), {0x0F, 1, 2, 'h', 'i', 0});
    link.inbox.emplace_back(data_packet(0, 1, frame));
    link.inbox.emplace_back(data_packet(0, 2, hex("02")));
    client.service();
    const auto found = blocks(client, 0);
    REQUIRE(found.size() == 2);
    CHECK(found[0].id == 6);
    CHECK(found[1].id == 15);

    // At 0 the host is dropped: every peer is gone and the connection closes
    // with the reason.
    service(client, 2);
    CHECK(client.status(0) == PeerStatus::LEAVING);
    client.service();
    CHECK(client.status(0) == PeerStatus::GONE);
    CHECK(client.status(1) == PeerStatus::GONE);
    CHECK(link.closed_with == std::vector{session::LeaveReason::CONNECTION_LOST});
    CHECK(blocks(client, 0).back() == Block{109, words({0, 1})});
}

TEST_CASE("a client takes a header naming itself as the host's, and drops other senders", "[session]") {
    ScriptedLink link;
    session::Session client(setup(3, 2, {&link}));
    link.inbox.emplace_back(data_packet(2, 1, hex("02")));
    client.service();
    CHECK(blocks(client, 0).size() == 1);

    link.inbox.emplace_back(data_packet(3, 1, hex("02")));
    link.inbox.emplace_back(data_packet(0, 2, hex("02")));
    client.service();
    // The packet from slot 3 ends the poll with nothing taken.
    CHECK(blocks(client, 0).size() == 1);
    client.service();
    CHECK(blocks(client, 0).size() == 2);
}

TEST_CASE("short packets and empty bodies end a client's poll", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.inbox.emplace_back(hex("01 02 03"));
    link.inbox.emplace_back(session::packet({.slot = 0, .type = session::PacketType::DATA, .value = 1}, {}));
    link.inbox.emplace_back(data_packet(0, 2, hex("02")));
    client.service();
    CHECK(link.inbox.size() == 2);
    client.service();
    // The empty body counted its sequence number.
    CHECK(client.expected_sequence(0) == 2);
    CHECK(link.inbox.size() == 1);
    client.service();
    CHECK(blocks(client, 0) == std::vector<Block>{{2, {}}});
}

TEST_CASE("the host reads every present connection in turn until a data packet", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    ScriptedLink third;
    session::Session host(setup(4, 0, {&first, &second, &third}, 100));
    // Slot 1 leaves cleanly: below 121 it stays 50 ticks, left (0) but present.
    REQUIRE(host.set_peer_state(1, LeaveReason::LEFT));
    CHECK(host.status(1) == PeerStatus::LEFT);
    CHECK(host.leaving_countdown(1) == 50);

    first.inbox.emplace_back(data_packet(1, 1, hex("02")));
    second.inbox.emplace_back(hex("01 02"));
    third.inbox.emplace_back(control_packet(3, session::PacketType::BARRIER_REQUEST, 1));
    third.inbox.emplace_back(data_packet(0, 1, hex("02")));
    host.service();
    // Slot 1's frame is taken (it is present) but not queued (not playing).
    CHECK(blocks(host, 1) == std::vector<Block>{{109, words({1, 3})}});
    // The rest of that poll reads one message from each: slot 2's short
    // packet, slot 3's request (answered to everyone present); slot 3's
    // frame waits for the next poll.
    CHECK(blocks(host, 3).empty());
    REQUIRE(second.sent.size() == 2);
    CHECK(second.sent[0] == data_packet(1, 1, hex("02")));
    CHECK(second.sent[1] == control_packet(0, session::PacketType::BARRIER_ACK, 3 | 1 << 4));
    host.service();
    CHECK(blocks(host, 3) == std::vector<Block>{{2, {}}});
}

TEST_CASE("the host drops a lost client after its countdown and tells the others", "[session]") {
    Wire first;
    Wire second;
    session::Session host(setup(3, 0, {&first.host_end, &second.host_end}));
    session::Session other(setup(3, 2, {&second.client_end}));
    first.host_end.state = 0;
    host.service();
    CHECK(host.status(1) == PeerStatus::LEAVING);
    CHECK(host.leaving_countdown(1) == 24);
    service(host, 23);
    CHECK(host.status(1) == PeerStatus::LEAVING);
    host.service();
    CHECK(host.status(1) == PeerStatus::GONE);
    CHECK(first.host_end.closed_with == std::vector{session::LeaveReason::CONNECTION_LOST});
    // Its queue still holds the leave commands: the mask waits for them.
    CHECK(blocks(host, 1) == std::vector<Block>{{109, words({1, 2})}, {109, words({1, 1})}});
    host.service();
    CHECK(host.mask() == 0xFFFFFFFF);
    CHECK(second.host_end.sent.empty());
    host.pop_inbound(1);
    host.pop_inbound(1);
    host.service();
    CHECK(host.mask() == 0xFFFFFFFD);
    REQUIRE(second.host_end.sent.size() == 1);
    CHECK(second.host_end.sent[0] == control_packet(0, session::PacketType::MASK, 0xFFFFFD));
    host.service();
    CHECK(second.host_end.sent.size() == 1);

    other.service();
    CHECK(other.status(1) == PeerStatus::GONE);
    CHECK(other.status(0) == PeerStatus::PLAYING);
    CHECK(blocks(other, 1) == std::vector<Block>{{109, words({1, 1})}});

    // What the remaining client sends goes nowhere else.
    second.host_end.inbox.emplace_back(data_packet(2, 1, hex("02")));
    host.service();
    CHECK(blocks(host, 2) == std::vector<Block>{{2, {}}});
    CHECK(first.host_end.sent.empty());
}

TEST_CASE("only the host's mask counts", "[session]") {
    ScriptedLink link;
    session::Session client(setup(3, 2, {&link}));
    link.inbox.emplace_back(control_packet(1, session::PacketType::MASK, 0));
    client.service();
    CHECK(client.status(1) == PeerStatus::PLAYING);
    // A type with no case is ignored too.
    link.inbox.emplace_back(control_packet(0, session::PacketType{7}, 0));
    client.service();
    CHECK(client.status(0) == PeerStatus::PLAYING);

    // The host's: peer 1 is missing, and missing again changes nothing.
    link.inbox.emplace_back(control_packet(0, session::PacketType::MASK, 0b101));
    client.service();
    CHECK(client.status(1) == PeerStatus::GONE);
    link.inbox.emplace_back(control_packet(0, session::PacketType::MASK, 0b101));
    client.service();
    CHECK(blocks(client, 1) == std::vector<Block>{{109, words({1, 1})}});
}

TEST_CASE("the barrier waits for the queues, then for every present peer", "[session]") {
    Wire wire;
    session::Session host(setup(2, 0, {&wire.host_end}));
    session::Session client(setup(2, 1, {&wire.client_end}));
    CHECK_FALSE(client.barrier());

    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    CHECK(client.barrier());
    CHECK(client.barrier_phase() == session::BarrierPhase::ARMED);
    service(client, 101);
    wire.client_end.backlog = 1;
    CHECK(client.barrier());
    wire.client_end.backlog = 0;

    // The request goes out; the host answers it as it polls.
    CHECK(client.barrier());
    CHECK(client.barrier_phase() == session::BarrierPhase::WAITING);
    CHECK(client.barrier_sequence() == 1);
    CHECK_FALSE(client.acknowledged(0));
    CHECK(client.acknowledged(1));
    CHECK(wire.client_end.sent.back() == control_packet(1, session::PacketType::BARRIER_REQUEST, 1));
    CHECK(client.barrier());
    host.service();
    CHECK(wire.host_end.sent.back() == control_packet(0, session::PacketType::BARRIER_ACK, 1 | 1 << 4));
    client.service();
    CHECK(client.acknowledged(0));
    CHECK_FALSE(client.barrier());
    CHECK(client.barrier_phase() == session::BarrierPhase::IDLE);

    // An acknowledgement for another peer or another sequence is ignored.
    host.pop_inbound(1);
    std::deque<commands::Command> again{command(commands::Id::FRAME_END)};
    REQUIRE(host.flush(again));
    service(host, 101);
    CHECK(host.barrier());
    CHECK(host.barrier_phase() == session::BarrierPhase::WAITING);
    wire.host_end.inbox.emplace_back(control_packet(1, session::PacketType::BARRIER_ACK, 1 | 1 << 4));
    wire.host_end.inbox.emplace_back(control_packet(1, session::PacketType::BARRIER_ACK, 0 | 2 << 4));
    host.service();
    host.service();
    CHECK_FALSE(host.acknowledged(1));
    // A peer gone needs no acknowledgement.
    REQUIRE(host.set_peer_state(1, LeaveReason::LEFT));
    CHECK(host.status(1) == PeerStatus::GONE);
    CHECK_FALSE(host.barrier());
}

TEST_CASE("leaving: the local slot, peers already gone, and the clean leave's queue", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    session::Session host(setup(3, 0, {&first, &second}, 100));
    CHECK_FALSE(host.set_peer_state(0, LeaveReason::LEFT));

    first.inbox.emplace_back(data_packet(1, 1, hex("02 06 02 0D 05")));
    // A body that does not decompress makes a block too large to keep.
    first.inbox.emplace_back(
        session::packet({.slot = 1, .type = session::PacketType::DATA, .value = 2}, Bytes(0x403, 0xFF)));
    first.inbox.emplace_back(data_packet(1, 3, hex("06")));
    host.service();
    host.service();
    host.service();
    const auto before = blocks(host, 1);
    REQUIRE(before.size() == 6);
    CHECK(before[4].payload.size() == 0x40C);

    REQUIRE(host.set_peer_state(1, LeaveReason::LEFT));
    // The control commands before the large block stay; the rest are lost.
    const auto after = blocks(host, 1);
    REQUIRE(after.size() == 3);
    CHECK(after[0].id == 6);
    CHECK(after[1].id == 13);
    CHECK(after[2] == Block{109, words({1, 3})});
    CHECK(host.leaving_countdown(1) == 50);
    CHECK(host.leaving_reason(1) == session::LeaveReason::LEFT);

    // A second leave still queues its command, but changes nothing else.
    host.set_peer_state(1, LeaveReason::LEFT);
    service(host, 50);
    CHECK(host.status(1) == PeerStatus::GONE);
    CHECK_FALSE(host.set_peer_state(1, LeaveReason::TIMED_OUT));
    CHECK(blocks(host, 1).back() == Block{109, words({1, 4})});

    // A time-out drops at once, whatever the version; a close that fails
    // is reported only to an engine.
    second.close_error = session::SOCKET_CLOSED;
    REQUIRE(host.set_peer_state(2, LeaveReason::TIMED_OUT));
    CHECK(host.take_reports().empty());
    CHECK(host.status(2) == PeerStatus::GONE);
    CHECK(second.closed_with == std::vector{session::LeaveReason::TIMED_OUT});
}

TEST_CASE("a client hears of other clients leaving without closing anything", "[session]") {
    ScriptedLink link;
    session::Session client(setup(3, 1, {&link}));
    REQUIRE(client.set_peer_state(2, LeaveReason::LEFT));
    CHECK(client.status(2) == PeerStatus::LEFT);
    CHECK(client.in_match(2));
    CHECK_FALSE(client.playing(2));
    REQUIRE(client.set_peer_state(2, LeaveReason::TIMED_OUT));
    CHECK(client.status(2) == PeerStatus::GONE);
    CHECK_FALSE(client.present(2));
    CHECK(link.closed_with.empty());
}

TEST_CASE("socket errors are reported once an engine is attached, each kind once", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    session::Session host(setup(3, 0, {&first, &second}));
    first.send_error = session::SOCKET_RESET;
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(host.flush(queue));
    service(host, 101);
    CHECK(host.take_reports().empty());

    host.attach_engine();
    first.idle_error = session::SOCKET_RESET;
    REQUIRE(host.flush(queue));
    service(host, 51);
    const std::vector<session::SocketReport> expected{
        {.slot = 1, .error = session::SOCKET_RESET, .call = session::SocketCall::HOST_RECEIVE},
        {.slot = 1, .error = session::SOCKET_RESET, .call = session::SocketCall::HOST_SEND}};
    CHECK(host.take_reports() == expected);
    CHECK(host.take_reports().empty());

    // The same error again is not reported; another one is, and 0 never.
    first.idle_error = 10053;
    second.idle_error = 0;
    host.service();
    CHECK(host.take_reports() ==
          std::vector<session::SocketReport>{{.slot = 1, .error = 10053, .call = session::SocketCall::HOST_RECEIVE}});

    // A failed relay, and a close that fails.
    second.send_error = session::SOCKET_RESET;
    first.idle_error = session::SOCKET_WOULD_BLOCK;
    first.inbox.emplace_back(data_packet(1, 1, hex("02")));
    host.service();
    second.close_error = session::SOCKET_CLOSED;
    REQUIRE(host.set_peer_state(2, LeaveReason::TIMED_OUT));
    CHECK(host.take_reports() ==
          std::vector<session::SocketReport>{
              {.slot = 2, .error = session::SOCKET_RESET, .call = session::SocketCall::HOST_RELAY},
              {.slot = 2, .error = session::SOCKET_CLOSED, .call = session::SocketCall::CLOSE}});
}

TEST_CASE("a client's socket errors", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    client.attach_engine();
    link.idle_error = session::SOCKET_RESET;
    link.send_error = session::SOCKET_RESET;
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END)};
    REQUIRE(client.flush(queue));
    service(client, 101);
    CHECK(client.take_reports() ==
          std::vector<session::SocketReport>{
              {.slot = 0, .error = session::SOCKET_RESET, .call = session::SocketCall::CLIENT_RECEIVE},
              {.slot = 0, .error = session::SOCKET_RESET, .call = session::SocketCall::CLIENT_SEND}});

    // Once the host is gone nothing more is read or sent.
    link.state = 0;
    client.service();
    service(client, 5);
    REQUIRE(client.status(0) == PeerStatus::GONE);
    link.capacities.clear();
    link.sent.clear();
    REQUIRE(client.flush(queue));
    service(client, 51);
    CHECK(link.capacities.empty());
    CHECK(link.sent.empty());
}

TEST_CASE("the poll stops while a peer's queue is half full", "[session]") {
    ScriptedLink link;
    session::Session client(setup(2, 1, {&link}));
    link.inbox.emplace_back(data_packet(0, 1, Bytes(session::FRAME_CAPACITY, 0x02)));
    link.inbox.emplace_back(data_packet(0, 2, hex("02")));
    client.service();
    CHECK(client.inbound(0).fill() >= 50);
    CHECK(link.inbox.size() == 1);

    while (!client.inbound(0).empty()) {
        client.pop_inbound(0);
    }

    client.service();
    CHECK(link.inbox.empty());
}

TEST_CASE("connecting asks the link that serves the peer", "[session]") {
    ScriptedLink first;
    ScriptedLink second;
    session::Session host(setup(3, 0, {&first, &second}));
    second.state = 2;
    CHECK_FALSE(host.connecting(0));
    CHECK_FALSE(host.connecting(1));
    CHECK(host.connecting(2));
}

TEST_CASE("the control commands", "[session]") {
    for (const std::uint32_t id : {6U, 13U, 15U, 109U, 110U, 111U, 112U, 116U}) {
        CHECK(session::control_command(id));
    }

    CHECK_FALSE(session::control_command(2));
    CHECK_FALSE(session::control_command(103));
}

TEST_CASE("a client gone from the match is taken back on a new connection, from the host's sequences",
          "[session][rejoin]") {
    // The new connection outlives the sessions that come to hold it.
    Wire again;
    Wire first;
    Wire second;
    session::Session host(setup(3, 0, {&first.host_end, &second.host_end}));
    session::Session other(setup(3, 2, {&second.client_end}));

    // Client 1 sends a frame, then its connection is lost and it is dropped.
    first.host_end.inbox.emplace_back(data_packet(1, 1, hex("02")));
    host.service();
    other.service();
    first.host_end.state = 0;
    service(host, 25);
    REQUIRE(host.status(1) == PeerStatus::GONE);
    host.pop_inbound(1);
    host.pop_inbound(1);
    host.pop_inbound(1);
    host.service();
    other.service();
    REQUIRE(other.status(1) == PeerStatus::GONE);
    REQUIRE(host.mask() == 0xFFFFFFFD);

    // The host and the other client go on: their sequences move.
    std::deque<commands::Command> frame{command(commands::Id{2})};
    host.flush(frame);
    host.drain_now();
    second.host_end.inbox.emplace_back(data_packet(2, 1, hex("02")));
    second.host_end.inbox.emplace_back(data_packet(2, 2, hex("02")));
    host.service();
    host.service();
    other.service();
    other.service();

    // Only a peer gone comes back, and never the host.
    CHECK_FALSE(host.take_back(0, again.host_end));
    CHECK_FALSE(host.take_back(2, again.host_end));
    CHECK_FALSE(host.take_back(3, again.host_end));
    CHECK_FALSE(other.take_back(1, again.host_end));

    const session::Rejoining rejoining = host.rejoining(1);
    CHECK(rejoining.expected == std::vector<std::uint32_t>{2, 1, 3});
    CHECK(rejoining.statuses == std::vector<PeerStatus>(3, PeerStatus::PLAYING));
    REQUIRE(host.take_back(1, again.host_end));
    CHECK(again.host_end.channel == wh::protocol::framing::Channel::GAME);
    CHECK(host.status(1) == PeerStatus::PLAYING);
    CHECK(host.expected_sequence(1) == 1);
    CHECK(host.mask() == 0xFFFFFFFF);
    CHECK(second.host_end.sent.back() == control_packet(0, session::PacketType::BACK, 1));
    CHECK_FALSE(host.take_back(1, again.host_end));

    session::Session back(session::Setup::make({.peers = 3,
                                                .local = 1,
                                                .logic_version = VERSION,
                                                .peer_versions = std::vector<std::int32_t>(3, VERSION),
                                                .rejoining = rejoining},
                                               {&again.client_end})
                              .value());
    CHECK(back.status(2) == PeerStatus::PLAYING);
    CHECK(back.expected_sequence(0) == 2);
    CHECK(back.expected_sequence(2) == 3);
    CHECK(back.next_sequence() == 1);
    // The BACK naming itself changes nothing.
    back.service();
    CHECK(blocks(back, 0).empty());

    // The other client hears it is back: what it sends now reaches the
    // other client in order, and the others' reach it with no gap.
    other.service();
    CHECK(other.status(1) == PeerStatus::PLAYING);
    CHECK(other.expected_sequence(1) == 1);
    std::deque<commands::Command> own{command(commands::Id{2})};
    back.flush(own);
    back.drain_now();
    second.host_end.inbox.emplace_back(data_packet(2, 3, hex("02")));
    host.service();
    host.service();
    other.service();
    back.service();
    CHECK(blocks(host, 1) == std::vector<Block>{{2, {}}});
    CHECK(blocks(other, 1).back() == Block{2, {}});
    CHECK(blocks(back, 2) == std::vector<Block>{{2, {}}});
}

TEST_CASE("a peer is back only on the host's word, for a peer of the match other than the client itself",
          "[session][rejoin]") {
    ScriptedLink link;
    session::Session client(setup(3, 2, {&link}));
    link.inbox.emplace_back(control_packet(0, session::PacketType::MASK, 0b101));
    client.service();
    REQUIRE(client.status(1) == PeerStatus::GONE);
    link.inbox.emplace_back(control_packet(1, session::PacketType::BACK, 1));
    link.inbox.emplace_back(control_packet(0, session::PacketType::BACK, 2));
    link.inbox.emplace_back(control_packet(0, session::PacketType::BACK, 3));
    client.service();
    client.service();
    client.service();
    CHECK(client.status(1) == PeerStatus::GONE);
    CHECK(client.status(3) == PeerStatus::LEAVING);
    link.inbox.emplace_back(control_packet(0, session::PacketType::BACK, 1));
    client.service();
    CHECK(client.status(1) == PeerStatus::PLAYING);
    // What it sent before it went stays.
    CHECK(blocks(client, 1) == std::vector<Block>{{109, words({1, 1})}});
}

TEST_CASE("a rejoining client's setup needs one sequence and status per participant, and never the host's",
          "[session][rejoin]") {
    ScriptedLink link;
    using session::SetupError;
    const auto rejoining = [&](std::size_t local, std::size_t expected, std::size_t statuses) {
        std::vector<session::Link*> links{&link};
        return session::Setup::make(
            {.peers = 2,
             .local = local,
             .logic_version = VERSION,
             .peer_versions = std::vector<std::int32_t>(2, VERSION),
             .rejoining = session::Rejoining{.expected = std::vector<std::uint32_t>(expected, 1),
                                             .statuses = std::vector<PeerStatus>(statuses, PeerStatus::PLAYING)}},
            std::move(links));
    };
    CHECK(rejoining(0, 2, 2).error() == SetupError::REJOINING_MISMATCH);
    CHECK(rejoining(1, 1, 2).error() == SetupError::REJOINING_MISMATCH);
    CHECK(rejoining(1, 2, 3).error() == SetupError::REJOINING_MISMATCH);
    CHECK(rejoining(1, 2, 2).has_value());
}
