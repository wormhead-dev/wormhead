// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wh::network {

// 127.0.0.1, every address of this machine, and everyone on the local
// network.
inline constexpr std::uint32_t LOOPBACK = 0x7F00'0001;
inline constexpr std::uint32_t ANY_ADDRESS = 0;
inline constexpr std::uint32_t BROADCAST = 0xFFFF'FFFF;
// The port the system picks when a socket is bound to it.
inline constexpr std::uint16_t ANY_PORT = 0;

// An IPv4 address, its first number in the highest byte, and a port.
struct Endpoint {
    std::uint32_t address = ANY_ADDRESS;
    std::uint16_t port = ANY_PORT;

    friend bool operator==(const Endpoint&, const Endpoint&) = default;
};

// The address as "127.0.0.1".
[[nodiscard]] std::string address_text(std::uint32_t address);

// The address `text` writes out as address_text() does: four numbers up to
// 255 with dots between, each in its fewest digits. None for anything else,
// a host's name among it, which only a lookup tells the address of.
[[nodiscard]] std::optional<std::uint32_t> written_address(std::string_view text);

}  // namespace wh::network
