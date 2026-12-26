// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session::StreamLink: a session's link over a connection the
// caller carries, its stream as WA.exe keeps it.
#include <wh/protocol/session/stream_link.hh>

#include <support/bytes_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <deque>
#include <vector>

namespace framing = wh::protocol::framing;
namespace session = wh::protocol::session;
namespace commands = wh::protocol::commands;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;

namespace {

Bytes game(const Bytes& body) { return framing::frame(framing::Channel::GAME, body); }

// A link whose stream is on the game channel, as the session puts it.
framing::Receiver on_game() { return framing::Receiver(framing::Channel::GAME); }

}  // namespace

TEST_CASE("a stream link delivers its channel's messages in any chunking", "[session][stream_link]") {
    session::StreamLink link(on_game());
    CHECK(link.connected());
    CHECK_FALSE(link.connecting());
    CHECK(link.receive(64).error() == session::SOCKET_WOULD_BLOCK);

    const Bytes bytes = game(hex("01 02 03"));
    link.push(std::span(bytes).first(2));
    CHECK(link.receive(64).error() == session::SOCKET_WOULD_BLOCK);
    link.push(std::span(bytes).subspan(2));
    CHECK(link.receive(64).value() == hex("01 02 03"));
}

TEST_CASE("a stream link answers a ping and sends its frames on its channel", "[session][stream_link]") {
    session::StreamLink link(on_game());
    link.push(framing::frame(framing::Channel::PING, {}));
    CHECK(link.receive(64).error() == session::SOCKET_WOULD_BLOCK);
    REQUIRE(link.send(hex("AA BB")).has_value());
    CHECK(link.send_backlog() == 10);

    link.set_unsent(3);
    CHECK(link.send_backlog() == 13);
    const Bytes pong = framing::frame(framing::Channel::PONG, {});
    Bytes expected = pong;
    const Bytes framed = game(hex("AA BB"));
    expected.insert(expected.end(), framed.begin(), framed.end());
    CHECK(link.take_outgoing() == expected);
    CHECK(link.send_backlog() == 3);
    CHECK(link.take_outgoing().empty());
}

TEST_CASE("a message past the capacity is dropped, as WA.exe reads 10035 after it", "[session][stream_link]") {
    session::StreamLink link(on_game());
    link.push(game(Bytes(100, 7)));
    link.push(game(hex("05")));
    CHECK(link.receive(16).error() == session::SOCKET_WOULD_BLOCK);
    CHECK(link.receive(16).value() == hex("05"));
}

TEST_CASE("a lost connection delivers what came, then fails with its error", "[session][stream_link]") {
    session::StreamLink link(on_game());
    link.push(game(hex("09")));
    link.lost();
    link.lost(10053);
    CHECK_FALSE(link.connected());
    CHECK(link.receive(64).value() == hex("09"));
    CHECK(link.receive(64).error() == session::SOCKET_RESET);
    CHECK(link.send(hex("01")).error() == session::SOCKET_RESET);
}

TEST_CASE("a link the session closed keeps its reason and takes nothing more", "[session][stream_link]") {
    session::StreamLink link(on_game());
    CHECK(link.close(session::LeaveReason::TIMED_OUT) == 0);
    CHECK(link.closed());
    CHECK(link.close_reason() == session::LeaveReason::TIMED_OUT);
    CHECK_FALSE(link.connected());
    link.push(game(hex("09")));
    CHECK(link.receive(64).error() == session::SOCKET_CLOSED);
    CHECK(link.send(hex("01")).error() == session::SOCKET_CLOSED);
}

TEST_CASE("the stream goes back to the lobby with the lobby messages kept", "[session][stream_link]") {
    session::StreamLink link(on_game());
    link.push(framing::frame(framing::Channel::LOBBY, hex("2A")));
    CHECK(link.receive(64).error() == session::SOCKET_WOULD_BLOCK);
    CHECK(link.take_outgoing() == framing::frame(framing::Channel::WRONG_CHANNEL, {}));

    framing::Receiver stream = link.take_receiver();
    CHECK(stream.kept_count() == 1);
    stream.set_channel(framing::Channel::LOBBY);
    CHECK(stream.receive(64).value() == hex("2A"));
}

TEST_CASE("a client's session runs over a stream link", "[session][stream_link]") {
    session::StreamLink link;
    auto setup = session::Setup::make(
        {.peers = 2, .local = 1, .logic_version = 500, .peer_versions = {500, 500}, .frame_capacity = 1017}, {&link});
    REQUIRE(setup.has_value());

    {
        session::Session online(std::move(setup).value());
        commands::Command frame;
        frame.id = commands::Id::FRAME_END;
        std::deque<commands::Command> queue{frame};
        REQUIRE(online.flush(queue));
        online.drain_now();
        const Bytes sent = link.take_outgoing();
        REQUIRE(sent.size() > framing::HEADER_SIZE);
        CHECK(sent[0] == static_cast<std::uint8_t>(framing::Channel::GAME));

        link.lost();
        online.service();
        CHECK_FALSE(online.playing(0));
    }

    // The session's end put the stream back on the lobby channel.
    framing::Receiver stream = link.take_receiver();
    CHECK(stream.channel() == framing::Channel::LOBBY);
}

TEST_CASE("a round-channel stream link closes transport on session drop while a standard one does not",
          "[session][stream_link]") {
    session::StreamLink standard_link;
    session::Session standard_session(
        session::Setup::make(
            {.peers = 2, .local = 0, .logic_version = 500, .peer_versions = {500, 500}, .frame_capacity = 1017},
            {&standard_link})
            .value());
    CHECK_FALSE(standard_link.round_transport());
    CHECK_FALSE(standard_link.closes_transport());
    REQUIRE(standard_session.set_peer_state(1, session::LeaveReason::LEFT));
    CHECK(standard_link.closed());
    CHECK_FALSE(standard_link.round_transport());
    CHECK_FALSE(standard_link.closes_transport());

    session::StreamLink round_link;
    {
        session::Session round_session(
            session::Setup::make(
                {.peers = 2, .local = 0, .logic_version = 500, .peer_versions = {500, 500}, .frame_capacity = 1017},
                {&round_link})
                .value());
        round_session.enable_round_channel();
        CHECK(round_link.round_transport());
        CHECK_FALSE(round_link.closes_transport());
        REQUIRE(round_session.set_peer_state(1, session::LeaveReason::LEFT));
        CHECK(round_link.closes_transport());
    }

    // Reusing the same link in a standard session resets the round-transport flag.
    session::Session reused_session(
        session::Setup::make(
            {.peers = 2, .local = 0, .logic_version = 500, .peer_versions = {500, 500}, .frame_capacity = 1017},
            {&round_link})
            .value());
    CHECK_FALSE(round_link.round_transport());
    CHECK_FALSE(round_link.closes_transport());
    static_cast<void>(reused_session.set_peer_state(1, session::LeaveReason::LEFT));
    CHECK_FALSE(round_link.closes_transport());
}
