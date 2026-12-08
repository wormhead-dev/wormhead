// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby: the line the host screen's chat box sends for what is
// typed in it, and the commands a player's box takes for itself.
#include <wh/protocol/lobby/chat_box.hh>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

namespace lobby = wh::protocol::lobby;
using lobby::away_command;
using lobby::chat_box_line;

TEST_CASE("a line typed in the chat box goes to everyone as it is typed", "[lobby][chat]") {
    CHECK(chat_box_line("evening. intermediate again?", "Ola") == "GLB:Ola:ALL:evening. intermediate again?");
    CHECK(chat_box_line("Caf\xE9 at 8: who's in?", "Ola") == "GLB:Ola:ALL:Caf\xE9 at 8: who's in?");
    // Nothing is trimmed: a line of spaces goes too.
    CHECK(chat_box_line("   ", "Ola") == "GLB:Ola:ALL:   ");
    CHECK(chat_box_line(" hi ", "Ola") == "GLB:Ola:ALL: hi ");
    CHECK(chat_box_line("", "Ola") == std::nullopt);
}

TEST_CASE("a line typed with /me sends an action in the sender's words, and one with /msg a line to one player",
          "[lobby][chat]") {
    CHECK(chat_box_line("/me waves", "Ola") == "SYS:Ola:ALL:Ola waves");
    CHECK(chat_box_line("/ME waves back", "Ola") == "SYS:Ola:ALL:Ola waves back");
    CHECK(chat_box_line("/msg Ewa psst", "Ola") == "PRV:Ola:Ewa:psst");
    CHECK(chat_box_line("/Msg Ewa two words", "Ola") == "PRV:Ola:Ewa:two words");
    // The nick it names is cut to 16 bytes.
    CHECK(chat_box_line("/msg ABCDEFGHIJKLMNOPQR hi", "Ola") == "PRV:Ola:ABCDEFGHIJKLMNOP:hi");

    // Without text, they send nothing.
    CHECK(chat_box_line("/me", "Ola") == std::nullopt);
    CHECK(chat_box_line("/me ", "Ola") == std::nullopt);
    CHECK(chat_box_line("/msg", "Ola") == std::nullopt);
    CHECK(chat_box_line("/msg Ewa", "Ola") == std::nullopt);
    CHECK(chat_box_line("/msg Ewa ", "Ola") == std::nullopt);
}

TEST_CASE("any other command sends nothing", "[lobby][chat]") {
    for (const std::string typed : {"/url", "/ver", "/time", "/stream", "/dance now", "/", "/ me", "/mess Ewa hi"}) {
        CAPTURE(typed);
        CHECK(chat_box_line(typed, "Ola") == std::nullopt);
    }
}

TEST_CASE("a player's box takes /afk and /away, in any case and whatever follows", "[lobby][chat]") {
    for (const std::string typed : {"/afk", "/AFK", "/away", "/Away", "/afk back soon", "/away "}) {
        CAPTURE(typed);
        CHECK(away_command(typed));
        CHECK(chat_box_line(typed, "Ola") == std::nullopt);
    }

    for (const std::string typed : {"afk", "away", "/afkk", "/awa", "/ afk", "/me afk", "", "/"}) {
        CAPTURE(typed);
        CHECK_FALSE(away_command(typed));
    }
}
