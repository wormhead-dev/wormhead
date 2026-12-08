// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/name_lookup.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using wh::network::NameLookup;
using wh::test::until;

TEST_CASE("a name that is an address is its own answer, and a copy shares it", "[network]") {
    const NameLookup lookup(std::string("192.0.2.7"));
    // A copy made before the answer came hears it too.
    const std::vector<NameLookup> copies{lookup};
    REQUIRE(until([&copies] { return copies.front().done(); }));
    CHECK(lookup.done());
    CHECK(lookup.addresses() == std::vector<std::uint32_t>{0xC000'0207U});
    CHECK(copies.front().addresses() == lookup.addresses());
}

TEST_CASE("an empty name has no address", "[network]") {
    const NameLookup lookup{std::string()};
    REQUIRE(until([&lookup] { return lookup.done(); }));
    CHECK(lookup.addresses().empty());
}
