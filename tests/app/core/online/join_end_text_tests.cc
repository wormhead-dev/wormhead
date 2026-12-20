// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/join_end_text.hh>

#include <wh/protocol/lobby/client.hh>

#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

using wh::app::join_end_text;
using End = wh::protocol::lobby::End;

TEST_CASE("each way a join ends has its own words, but the player's own leaving", "[app]") {
    CHECK(join_end_text(End::NONE).empty());
    CHECK(join_end_text(End::LEFT).empty());

    std::set<std::string> said;
    for (const End end :
         {End::TIMED_OUT, End::CONNECTION_LOST, End::PASSWORD_TIMED_OUT, End::WRONG_PASSWORD, End::NICK_REFUSED,
          End::GAME_FULL, End::WRONG_GAME_ID, End::WRONG_PROTOCOL, End::UNSUPPORTED_HOST, End::INVALID_DATA,
          End::UNPLAYABLE_RULES, End::GAME_CLOSED, End::START_REFUSED, End::STARTED, End::ROUND_UNFINISHED}) {
        CAPTURE(end);
        CHECK_FALSE(join_end_text(end).empty());
        CHECK(said.insert(join_end_text(end)).second);
    }

    // Both end a match the player was in.
    CHECK(join_end_text(End::QUIT_TAKEN) == join_end_text(End::ROUND_UNFINISHED));
    CHECK(join_end_text(End::NICK_REFUSED) == "A player there has your name, or the game doesn't take it.");
    CHECK(join_end_text(End::STARTED) == "The game started.");
    CHECK(join_end_text(End::GAME_CLOSED) == "The host removed you from the game.");
    CHECK(join_end_text(End::UNPLAYABLE_RULES) == "This version of WORMHEAD can't play the game's rules.");
}
