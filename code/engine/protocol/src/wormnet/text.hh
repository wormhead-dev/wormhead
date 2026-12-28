// SPDX-License-Identifier: GPL-3.0-or-later
// Text helpers the WormNET parsers share. WA.exe compares tag and header
// names with _strnicmp, which folds ASCII letters only (any locale): that
// comparison is wh/ids/ascii.hh's.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace wh::protocol::wormnet::text {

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
