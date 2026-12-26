// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::framing: the header layout and every receive rule.
#include <wh/protocol/framing.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

namespace framing = wh::protocol::framing;
using framing::Channel;
using Bytes = std::vector<std::uint8_t>;

namespace {

const Bytes PONG{4, 0, 4, 0};
const Bytes WRONG_CHANNEL{5, 0, 4, 0};

Bytes concat(std::initializer_list<Bytes> parts) {
    Bytes all;

    for (const auto& part : parts) {
        all.insert(all.end(), part.begin(), part.end());
    }

    return all;
}

}  // namespace

TEST_CASE("frame layout", "[framing]") {
    CHECK(framing::frame(Channel::GAME, Bytes{0xAA, 0xBB}) == Bytes{2, 0, 6, 0, 0xAA, 0xBB});
    CHECK(framing::frame(Channel::LOBBY, {}) == Bytes{1, 0, 4, 0});
    CHECK(framing::frame(Channel::LOBBY, Bytes(300, 1))[2] == 0x30);
    CHECK(framing::frame(Channel::LOBBY, Bytes(300, 1))[3] == 0x01);
    // The length is the low 16 bits of size + 4, as WA.exe stores it.
    const Bytes framed = framing::frame(Channel::GAME, Bytes(65532, 7));
    CHECK(framed.size() == 65536);
    CHECK(framed[2] == 0);
    CHECK(framed[3] == 0);
}

TEST_CASE("messages for the current channel arrive in any chunking", "[framing]") {
    const Bytes stream =
        concat({framing::frame(Channel::GAME, Bytes{1, 2, 3}), framing::frame(Channel::GAME, Bytes(500, 9))});
    std::mt19937 rng(3);

    for (int trial = 0; trial < 200; ++trial) {
        framing::Receiver receiver(Channel::GAME);
        std::vector<Bytes> bodies;

        for (std::size_t offset = 0; offset < stream.size();) {
            const std::size_t end = std::min(stream.size(), offset + 1 + rng() % 40);
            receiver.push(std::span(stream).subspan(offset, end - offset));
            offset = end;

            for (auto body = receiver.receive(4096); body; body = receiver.receive(4096)) {
                bodies.push_back(*body);
            }

            CHECK(receiver.receive(4096).error() == framing::ReceiveError::NO_MESSAGE);
        }

        REQUIRE(bodies.size() == 2);
        CHECK(bodies[0] == Bytes{1, 2, 3});
        CHECK(bodies[1] == Bytes(500, 9));
        CHECK(receiver.take_replies().empty());
    }
}

TEST_CASE("a ping is answered with a pong", "[framing]") {
    framing::Receiver receiver(Channel::GAME);
    receiver.push(framing::frame(Channel::PING, {}));
    receiver.push(framing::frame(Channel::GAME, Bytes{5}));
    CHECK(receiver.receive(100) == Bytes{5});
    CHECK(receiver.take_replies() == std::vector<Bytes>{PONG});
    CHECK(receiver.take_replies().empty());
}

TEST_CASE("lobby messages in the game are noticed and kept", "[framing]") {
    framing::Receiver receiver(Channel::GAME);
    receiver.push(framing::frame(Channel::LOBBY, Bytes{0x11}));
    receiver.push(framing::frame(Channel::LOBBY, Bytes{0x22, 0x23}));
    receiver.push(framing::frame(Channel::PONG, {}));          // dropped silently
    receiver.push(framing::frame(Channel::WRONG_CHANNEL, {}));  // dropped silently
    receiver.push(framing::frame(static_cast<Channel>(0), Bytes{1}));
    CHECK(receiver.pending_length().error() == framing::ReceiveError::NO_MESSAGE);
    CHECK(receiver.kept_count() == 2);
    CHECK(receiver.take_replies() == std::vector<Bytes>{WRONG_CHANNEL, WRONG_CHANNEL});

    // Back in the lobby, the kept messages come first, in order.
    receiver.set_channel(Channel::LOBBY);
    CHECK(receiver.channel() == Channel::LOBBY);
    receiver.push(framing::frame(Channel::LOBBY, Bytes{0x33}));
    CHECK(receiver.pending_length() == 5u);
    CHECK(receiver.receive(4).error() == framing::ReceiveError::TOO_LARGE);  // the capacity counts the header
    CHECK(receiver.kept_count() == 2);                                       // too large: still kept
    CHECK(receiver.receive(5) == Bytes{0x11});
    CHECK(receiver.receive(6) == Bytes{0x22, 0x23});
    CHECK(receiver.receive(5) == Bytes{0x33});

    // A game message in the lobby is noticed, not kept.
    receiver.push(framing::frame(Channel::GAME, Bytes{1}));
    CHECK_FALSE(receiver.receive(100).has_value());
    CHECK(receiver.kept_count() == 0);
    CHECK(receiver.take_replies() == std::vector<Bytes>{WRONG_CHANNEL});
}

TEST_CASE("lobby messages kept in the game are held to the newest 64", "[framing]") {
    framing::Receiver receiver(Channel::GAME);

    for (std::uint8_t index = 0; index < framing::KEPT_LOBBY_MESSAGES + 2; ++index) {
        receiver.push(framing::frame(Channel::LOBBY, Bytes{index}));
    }

    CHECK(receiver.pending_length().error() == framing::ReceiveError::NO_MESSAGE);
    CHECK(receiver.kept_count() == framing::KEPT_LOBBY_MESSAGES);
    // The two oldest went.
    receiver.set_channel(Channel::LOBBY);
    CHECK(receiver.receive(5) == Bytes{2});
    CHECK(receiver.take_replies().size() == framing::KEPT_LOBBY_MESSAGES + 2);
}

TEST_CASE("a lobby message on another channel is noticed but not kept", "[framing]") {
    framing::Receiver receiver(Channel::PONG);
    receiver.push(framing::frame(Channel::LOBBY, Bytes{7}));
    CHECK_FALSE(receiver.receive(100).has_value());
    CHECK(receiver.kept_count() == 0);
    CHECK(receiver.take_replies().size() == 1);
}

TEST_CASE("headers shorter than 4 are dropped with their 4 bytes", "[framing]") {
    framing::Receiver receiver(Channel::GAME);
    receiver.push(Bytes{2, 0, 3, 0});
    receiver.push(Bytes{2, 0, 0, 0});
    receiver.push(framing::frame(Channel::GAME, Bytes{8}));
    CHECK(receiver.receive(100) == Bytes{8});
}

TEST_CASE("a message from the stream that is too large is dropped", "[framing]") {
    framing::Receiver receiver(Channel::GAME);
    receiver.push(framing::frame(Channel::GAME, Bytes(10, 1)));
    receiver.push(framing::frame(Channel::GAME, Bytes{2}));
    CHECK(receiver.receive(13).error() == framing::ReceiveError::TOO_LARGE);
    CHECK(std::ranges::equal(receiver.dropped_prefix(), Bytes{1, 1}));
    CHECK(receiver.receive(13) == Bytes{2});
    CHECK(receiver.dropped_prefix().empty());
    CHECK(receiver.receive(13).error() == framing::ReceiveError::NO_MESSAGE);

    // An oversized frame with fewer than two payload bytes leaves the prefix empty.
    receiver.push(framing::frame(Channel::GAME, Bytes{9}));
    CHECK(receiver.receive(4).error() == framing::ReceiveError::TOO_LARGE);
    CHECK(receiver.dropped_prefix().empty());
}

TEST_CASE("an incomplete message waits for its bytes", "[framing]") {
    framing::Receiver receiver(Channel::GAME);
    const Bytes message = framing::frame(Channel::GAME, Bytes{1, 2, 3, 4});
    receiver.push(std::span(message).first(3));
    CHECK_FALSE(receiver.pending_length().has_value());
    receiver.push(std::span(message).subspan(3, 3));
    CHECK_FALSE(receiver.pending_length().has_value());
    receiver.push(std::span(message).subspan(6));
    CHECK(receiver.pending_length() == 8u);
    CHECK(receiver.receive(8) == Bytes{1, 2, 3, 4});
}
