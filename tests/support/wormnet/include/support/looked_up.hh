// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/name_lookup.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

namespace wh::test {

// This machine's addresses as the app's run looks them up, here only
// `address`, an address the system answers at once with no network asked.
// It is done, as the app's own lookup is long before a game is hosted.
[[nodiscard]] inline network::NameLookup looked_up(std::string_view address) {
    network::NameLookup lookup{std::string(address)};
    REQUIRE(until([&lookup] { return lookup.done(); }));
    return lookup;
}

}  // namespace wh::test
