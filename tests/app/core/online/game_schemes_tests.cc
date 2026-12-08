// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/game_schemes.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/protocol/lobby/client.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>

using wh::app::GameSchemes;

namespace lobby = wh::protocol::lobby;

TEST_CASE("a lobby's built-in schemes are the game's, 1 to 17, and no other index is one", "[app]") {
    const GameSchemes schemes(wh::assets::test::made_builtin_schemes());
    const std::int32_t index = GENERATE(1, 2, 13, 17);
    CAPTURE(index);
    CHECK(schemes.builtin(index) == wh::assets::test::made_builtin_schemes().load(index).bytes);

    const std::int32_t none = GENERATE(-1, 0, 18, 100);
    CAPTURE(none);
    CHECK_FALSE(schemes.builtin(none).has_value());
}

TEST_CASE("a lobby's extended options default as the game's and are held to their ranges", "[app]") {
    const GameSchemes schemes(wh::assets::test::made_builtin_schemes());
    CHECK(std::ranges::equal(schemes.default_extended(), wh::assets::default_extended_options()));

    lobby::SchemeBody body = schemes.builtin(2).value();
    CHECK(schemes.extended_valid(body));
    // The data version takes 0 alone.
    body.at(lobby::SCHEME_EXTENDED_OFFSET) = 1;
    CHECK_FALSE(schemes.extended_valid(body));
}

TEST_CASE("a lobby has no built-in schemes until it is given the game's", "[app]") {
    GameSchemes schemes;
    CHECK_FALSE(schemes.builtin(2).has_value());
    schemes.use(wh::assets::test::made_builtin_schemes());
    CHECK(schemes.builtin(2) == wh::assets::test::made_builtin_schemes().load(2).bytes);
}
