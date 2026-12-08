// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/wormnet/host_address.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::protocol::wormnet {

namespace {

// An address block: the addresses whose bits under `mask` are `first`'s.
struct Block {
    std::uint32_t first = 0;
    std::uint32_t mask = 0;

    [[nodiscard]] bool holds(std::uint32_t address) const { return (address & mask) == first; }
};

// The private blocks WA.exe knows, in its order.
constexpr std::array PRIVATE_BLOCKS{
    Block{.first = 0x0A00'0000, .mask = 0xFF00'0000},  // 10/8
    Block{.first = 0xAC10'0000, .mask = 0xFFF0'0000},  // 172.16/12
    Block{.first = 0xC0A8'0000, .mask = 0xFFFF'0000},  // 192.168/16
    Block{.first = 0xA9FE'0000, .mask = 0xFFFF'0000},  // 169.254/16
};
constexpr Block LOOPBACK_BLOCK{.first = 0x7F00'0000, .mask = 0xFF00'0000};  // 127/8

}  // namespace

bool private_address(std::uint32_t address) {
    return std::ranges::any_of(PRIVATE_BLOCKS, [address](const Block& block) { return block.holds(address); });
}

std::optional<std::uint32_t> hosting_address(std::span<const std::uint32_t> machine) {
    const auto found = std::ranges::find_if(
        machine, [](std::uint32_t address) { return !private_address(address) && !LOOPBACK_BLOCK.holds(address); });
    return found != machine.end() ? std::optional(*found) : std::nullopt;
}

}  // namespace wh::protocol::wormnet
