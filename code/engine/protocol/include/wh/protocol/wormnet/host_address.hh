// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet: the address WA.exe 3.8.1 lists the games it hosts at,
// as it picks it from the machine's own as it starts, unless Force IP keeps
// the one typed in its Network settings (NetSettings' AddressOverride and
// LocalAddress): the first that is not a private one, 10/8, 172.16/12,
// 192.168/16 or 169.254/16. With none, the listing's connection to the server
// gives its own local address (Listing). WORMHEAD's own: a loopback address
// (127/8), which no other machine reaches, is passed over too; Windows names
// none for a machine with a network. Not done: Force IP, and the IRC server's
// word for the host, the host field of its WHO reply for WA.exe's own nick,
// which replaces either.
#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace wh::protocol::wormnet {

// Addresses are IPv4, their first number in the highest byte.
[[nodiscard]] bool private_address(std::uint32_t address);

// The first of the machine's addresses that is neither private nor
// loopback; none when every one is.
[[nodiscard]] std::optional<std::uint32_t> hosting_address(std::span<const std::uint32_t> machine);

}  // namespace wh::protocol::wormnet
