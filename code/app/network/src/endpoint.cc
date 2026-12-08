// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/endpoint.hh>

#include <charconv>
#include <cstddef>
#include <format>
#include <system_error>

namespace wh::network {

namespace {

constexpr int NUMBERS = 4;
constexpr std::uint32_t HIGHEST = 255;
constexpr unsigned BITS_A_NUMBER = 8;

}  // namespace

std::string address_text(std::uint32_t address) {
    return std::format("{}.{}.{}.{}", address >> 24U, (address >> 16U) & 0xFFU, (address >> 8U) & 0xFFU,
                       address & 0xFFU);
}

std::optional<std::uint32_t> written_address(std::string_view text) {
    std::uint32_t address = 0;
    for (int number = 0; number < NUMBERS; ++number) {
        if (number > 0) {
            if (!text.starts_with('.')) {
                return std::nullopt;
            }
            text.remove_prefix(1);
        }

        const char* const first = text.data();
        std::uint32_t value = 0;
        const std::from_chars_result read = std::from_chars(first, first + text.size(), value);
        const auto digits = static_cast<std::size_t>(read.ptr - first);
        // A number with a zero before it is base eight to some systems:
        // that one is theirs to read.
        if (read.ec != std::errc{} || value > HIGHEST || (digits > 1 && text.front() == '0')) {
            return std::nullopt;
        }
        address = (address << BITS_A_NUMBER) | value;
        text.remove_prefix(digits);
    }

    return text.empty() ? std::optional(address) : std::nullopt;
}

}  // namespace wh::network
