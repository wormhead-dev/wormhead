// SPDX-License-Identifier: GPL-3.0-or-later
#include <wire_text.hh>

#include <catch2/catch_test_macros.hpp>

using wh::wormnet::wire_from_utf8;

TEST_CASE("a typed text goes to WormNET in its letters, and what they lack is a question mark", "[wormnet]") {
    CHECK(wire_from_utf8("Garden party") == "Garden party");
    // "Żółw's ☺ café 😀": no Ż, ł, ☺ or 😀 in Windows-1252; ó and é are one
    // byte each.
    CHECK(wire_from_utf8("\xC5\xBB\xC3\xB3\xC5\x82w's \xE2\x98\xBA caf\xC3\xA9 \xF0\x9F\x98\x80") ==
          "?\xF3?w's ? caf\xE9 ?");
    // Bytes that are no UTF-8, each on its own, and a character cut short.
    CHECK(wire_from_utf8("a\x80\xFF"
                         "b\xE2\x98") == "a??b?");
    // One cut short in the middle of the text keeps the letters after it.
    CHECK(wire_from_utf8("\xC3"
                         "A") == "?A");
    CHECK(wire_from_utf8("\xE2\x98"
                         "AB") == "?AB");
    CHECK(wire_from_utf8("\xF0\x9F"
                         "\xC3\xA9") == "?\xE9");
    CHECK(wire_from_utf8("").empty());
}
