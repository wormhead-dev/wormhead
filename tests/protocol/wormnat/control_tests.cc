// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnat::Control: the WormNAT2 proxy's words read in any
// chunking, the game's port and the address it is advertised at, the
// players' ports in order, and the first words that list no game.
#include <wh/protocol/wormnat/control.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace wormnat = wh::protocol::wormnat;
using wormnat::Control;
using wormnat::ControlStep;

namespace {

// A word as the proxy sends it, little-endian.
std::vector<std::uint8_t> word(std::uint16_t value) {
    return {static_cast<std::uint8_t>(value & 0xFFU), static_cast<std::uint8_t>(value >> 8U)};
}

}  // namespace

TEST_CASE("the proxy's first word is the game's port, the later ones its players'", "[wormnat]") {
    Control control;
    CHECK(control.step() == ControlStep::WAITING);
    CHECK_FALSE(control.game_port().has_value());

    control.received(word(40'123));
    CHECK(control.step() == ControlStep::OPEN);
    CHECK(control.game_port() == 40'123);
    CHECK_FALSE(control.take_player().has_value());

    std::vector<std::uint8_t> players = word(50'001);
    const std::vector<std::uint8_t> second = word(17'011);
    players.insert(players.end(), second.begin(), second.end());
    control.received(players);
    CHECK(control.take_player() == 50'001);
    CHECK(control.take_player() == 17'011);
    CHECK_FALSE(control.take_player().has_value());
    CHECK(control.game_port() == 40'123);
}

TEST_CASE("the proxy's words in any chunking", "[wormnat]") {
    Control control;

    // 0x1234 then 0xABCD, one byte at a time, and a half word left over.
    for (const std::uint8_t byte : {std::uint8_t{0x34}, std::uint8_t{0x12}, std::uint8_t{0xCD}}) {
        control.received(std::vector<std::uint8_t>{byte});
    }

    CHECK(control.game_port() == 0x1234);
    CHECK_FALSE(control.take_player().has_value());
    control.received(std::vector<std::uint8_t>{0xAB, 0x01});
    CHECK(control.take_player() == 0xABCD);
    CHECK_FALSE(control.take_player().has_value());

    // Nothing read changes nothing.
    control.received({});
    CHECK_FALSE(control.take_player().has_value());
}

TEST_CASE("a first word of 0 or 0xFFFF lists no game", "[wormnat]") {
    for (const std::uint16_t first : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
        Control control;
        std::vector<std::uint8_t> bytes = word(first);
        const std::vector<std::uint8_t> later = word(50'001);
        bytes.insert(bytes.end(), later.begin(), later.end());
        control.received(bytes);
        CHECK(control.step() == ControlStep::REFUSED);
        CHECK_FALSE(control.game_port().has_value());
        CHECK_FALSE(control.take_player().has_value());

        // Whatever comes later is not read.
        control.received(word(40'000));
        CHECK(control.step() == ControlStep::REFUSED);
        CHECK_FALSE(control.take_player().has_value());
    }
}

TEST_CASE("a player's port 0 is no connection; 0xFFFF is a port", "[wormnat]") {
    Control control;
    control.received(word(40'000));
    control.received(word(0));
    control.received(word(0xFFFF));
    CHECK(control.take_player() == 0xFFFF);
    CHECK_FALSE(control.take_player().has_value());
}

TEST_CASE("the game is advertised at the proxy's name and its port", "[wormnat]") {
    CHECK(wormnat::advertised_address(wormnat::PROXY_HOST, 40'123) == "proxy.wormnet.net:40123");
    CHECK(wormnat::advertised_address(wormnat::PROXY_HOST, 17'011) == "proxy.wormnet.net:17011");
    CHECK(wormnat::advertised_address(wormnat::PROXY_HOST, 1) == "proxy.wormnet.net:1");
    CHECK(wormnat::advertised_address("127.0.0.1", 40'123) == "127.0.0.1:40123");
    CHECK(wormnat::PROXY_HOST == "proxy.wormnet.net");
    CHECK(wormnat::CONTROL_PORT == 9301);
}
