// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/refusal_text.hh>

#include <wh/protocol/lobby/host.hh>
#include <wh/wormnet/lobby/lobby_refusal.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>

using wh::app::refusal_text;
using wh::protocol::lobby::Refusal;
using wh::wormnet::LobbyRefusal;

namespace {

constexpr std::string_view HOST = "Ola";

LobbyRefusal refused(std::string_view nick, Refusal refusal) {
    return {.nick = std::string(nick), .address = "192.168.1.5", .refusal = refusal};
}

}  // namespace

TEST_CASE("a player turned away is told of by why, in a room or on the local network", "[app]") {
    const bool in_room = GENERATE(false, true);
    CHECK(refusal_text(refused("Ewa", Refusal::GAME_FULL), HOST, in_room) == "The game is full.");
    CHECK(refusal_text(refused("", Refusal::NICK_NOT_VALID), HOST, in_room) ==
          "Its name is empty, or has a letter the game doesn't take.");
    CHECK(refusal_text(refused("Ewa", Refusal::PLAYER_NOT_VALID), HOST, in_room) ==
          "It sent a player the game doesn't take.");
    CHECK(refusal_text(refused("Ewa", Refusal::WRONG_PASSWORD), HOST, in_room) == "It gave the wrong password.");
    CHECK(refusal_text(refused("Ewa", Refusal::TOO_OLD), HOST, in_room) == "Its Worms Armageddon is too old to join.");
}

TEST_CASE("a player with the host's own name is told so, as on one computer with the same name in both games",
          "[app]") {
    CHECK(refusal_text(refused("Ola", Refusal::NICK_TAKEN), HOST, false) == "It has the same name as you.");
    CHECK(refusal_text(refused("Ewa", Refusal::NICK_TAKEN), HOST, false) ==
          "Another player in the game has that name.");
}

TEST_CASE("a join that names another game is told of by where the game is listed", "[app]") {
    CHECK(refusal_text(refused("Ewa", Refusal::WRONG_GAME_ID), HOST, true) ==
          "It didn't come from WormNET's list, where a game in a room takes its players from.");
    CHECK(refusal_text(refused("Ewa", Refusal::WRONG_GAME_ID), HOST, false) ==
          "It asked for another game than this one.");
}
