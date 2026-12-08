// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/endpoint.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>

using wh::network::address_text;
using wh::network::written_address;

TEST_CASE("an address reads as its four numbers, the highest byte first", "[network]") {
    CHECK(address_text(wh::network::LOOPBACK) == "127.0.0.1");
    CHECK(address_text(wh::network::ANY_ADDRESS) == "0.0.0.0");
    CHECK(address_text(wh::network::BROADCAST) == "255.255.255.255");
    CHECK(address_text(0xC0A8'0117) == "192.168.1.23");
}

TEST_CASE("an address written out is read back, and nothing else is taken for one", "[network]") {
    CHECK(written_address("127.0.0.1") == wh::network::LOOPBACK);
    CHECK(written_address("0.0.0.0") == wh::network::ANY_ADDRESS);
    CHECK(written_address("255.255.255.255") == wh::network::BROADCAST);
    CHECK(written_address("192.168.1.23") == 0xC0A8'0117);
    for (const std::uint32_t address : {0x0102'0304U, 0x0A00'0007U, 0xFF00'FF00U}) {
        CHECK(written_address(address_text(address)) == address);
    }

    // A name, too few numbers or too many, one too high or too long to
    // count, and anything around the numbers.
    for (const std::string_view text :
         {"",         "localhost", "games.example", "1.2.3",     "1.2.3.4.5",         "1.2.3.",      ".1.2.3",
          "1..2.3",   "1.2.3.4.",  "256.0.0.1",     "1.2.3.256", "99999999999.1.1.1", "1.2.3.4 ",    " 1.2.3.4",
          "1.2.3.4a", "+1.2.3.4",  "-1.2.3.4",      "1.2.-3.4",  "0x7f.0.0.1",        "127.0.0.1:80"}) {
        CAPTURE(text);
        CHECK_FALSE(written_address(text).has_value());
    }

    // A zero before a number is another base to some systems: theirs to
    // read, through a lookup.
    CHECK_FALSE(written_address("010.0.0.1").has_value());
    CHECK_FALSE(written_address("10.0.0.01").has_value());
    CHECK_FALSE(written_address("00.0.0.0").has_value());
}
