// SPDX-License-Identifier: GPL-3.0-or-later
// Text helpers the WormNET parsers share. WA.exe compares tag and header
// names with _strnicmp, which folds ASCII letters only (any locale).
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace wh::protocol::wormnet::text {

constexpr char ascii_lower(char letter) {
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
}

constexpr bool starts_with_folded(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           std::ranges::equal(text.substr(0, prefix.size()), prefix,
                              [](char left, char right) { return ascii_lower(left) == ascii_lower(right); });
}

constexpr bool equal_folded(std::string_view left, std::string_view right) {
    return left.size() == right.size() && std::ranges::equal(left, right, [](char first, char second) {
               return ascii_lower(first) == ascii_lower(second);
           });
}

constexpr bool is_digit(char letter) { return letter >= '0' && letter <= '9'; }

// A connection's bytes as the characters they are.
inline std::string_view as_text(std::span<const std::uint8_t> bytes) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): char may alias any bytes
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

constexpr std::string_view skip_spaces(std::string_view text) {
    const std::size_t start = text.find_first_not_of(' ');
    return start == std::string_view::npos ? std::string_view{} : text.substr(start);
}

}  // namespace wh::protocol::wormnet::text
