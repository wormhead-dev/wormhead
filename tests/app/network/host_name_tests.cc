// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/host_name.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("this machine has a name, which its own addresses are looked up by", "[network]") {
    // Which name is the machine's. It is only read here: looking it up could
    // ask the network.
    const std::string name = wh::network::host_name();
    CAPTURE(name);
    CHECK_FALSE(name.empty());
    CHECK(name.find('\0') == std::string::npos);
}
