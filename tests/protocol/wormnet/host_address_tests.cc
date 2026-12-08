// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet: the address WA.exe lists the games it hosts at, as
// it picks it from the machine's own.
#include <wh/protocol/wormnet/host_address.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::protocol::wormnet::hosting_address;
using wh::protocol::wormnet::private_address;

TEST_CASE("the private blocks are 10/8, 172.16/12, 192.168/16 and 169.254/16, edge to edge", "[wormnet]") {
    for (const std::uint32_t address : {0x0A00'0000U, 0x0AFF'FFFFU, 0xAC10'0000U, 0xAC1F'FFFFU, 0xC0A8'0000U,
                                        0xC0A8'FFFFU, 0xA9FE'0000U, 0xA9FE'FFFFU}) {
        CAPTURE(address);
        CHECK(private_address(address));
    }

    for (const std::uint32_t address : {0x09FF'FFFFU, 0x0B00'0000U, 0xAC0F'FFFFU, 0xAC20'0000U, 0xC0A7'FFFFU,
                                        0xC0A9'0000U, 0xA9FD'FFFFU, 0xA9FF'0000U, 0x7F00'0001U, 0xCB00'7107U}) {
        CAPTURE(address);
        CHECK_FALSE(private_address(address));
    }
}

TEST_CASE("a game is hosted at the machine's first address that is neither private nor loopback", "[wormnet]") {
    // 192.168.1.10, 127.0.1.1, 203.0.113.7 and 198.51.100.2.
    const std::vector<std::uint32_t> machine{0xC0A8'010AU, 0x7F00'0101U, 0xCB00'7107U, 0xC633'6402U};
    CHECK(hosting_address(machine) == 0xCB00'7107U);
    CHECK(hosting_address(std::vector<std::uint32_t>{0xC633'6402U}) == 0xC633'6402U);

    // A machine behind a router has none: its connection to the server
    // gives the address then.
    CHECK(hosting_address(std::vector<std::uint32_t>{0xC0A8'010AU, 0x0A00'0007U, 0x7F00'0001U}) == std::nullopt);
    CHECK(hosting_address({}) == std::nullopt);
}
