// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/ascii.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::ids;

TEST_CASE("only ASCII letters fold to lower case", "[ascii]") {
    CHECK(ascii_lower('A') == 'a');
    CHECK(ascii_lower('Z') == 'z');
    CHECK(ascii_lower('a') == 'a');
    CHECK(ascii_lower('@') == '@');
    CHECK(ascii_lower('[') == '[');
    CHECK(ascii_lower('\xC4') == '\xC4');
    CHECK(ascii_lowered("Data\\GFX\\Gfx.DIR") == "data\\gfx\\gfx.dir");
}

TEST_CASE("only the 52 ASCII letters are letters", "[ascii]") {
    CHECK(ascii_letter('A'));
    CHECK(ascii_letter('Z'));
    CHECK(ascii_letter('a'));
    CHECK(ascii_letter('z'));
    CHECK_FALSE(ascii_letter('@'));
    CHECK_FALSE(ascii_letter('['));
    CHECK_FALSE(ascii_letter('`'));
    CHECK_FALSE(ascii_letter('{'));
    CHECK_FALSE(ascii_letter('0'));
    CHECK_FALSE(ascii_letter('\xC4'));
}

TEST_CASE("names compare and order ignoring the case of ASCII letters", "[ascii]") {
    CHECK(equal_ignoring_case("User\\Schemes", "USER\\schemes"));
    CHECK_FALSE(equal_ignoring_case("User", "Users"));
    CHECK_FALSE(equal_ignoring_case("\xC4", "\xE4"));

    CHECK(less_ignoring_case("alpha", "BETA"));
    CHECK_FALSE(less_ignoring_case("BETA", "alpha"));
    CHECK_FALSE(less_ignoring_case("Same", "sAME"));
}

TEST_CASE("a prefix or suffix matches in any case", "[ascii]") {
    CHECK(starts_with_ignoring_case("Gamepad.Button1", "gamepad."));
    CHECK_FALSE(starts_with_ignoring_case("Gamep", "gamepad."));
    CHECK_FALSE(starts_with_ignoring_case("Key#12", "gamepad."));
    CHECK_FALSE(starts_with_ignoring_case("Keyboard.Button1", "gamepad."));

    CHECK(ends_with_ignoring_case("Intermediate.WSC", ".wsc"));
    CHECK_FALSE(ends_with_ignoring_case("sc", ".wsc"));
    CHECK_FALSE(ends_with_ignoring_case("Team.wgt", ".wsc"));
}
