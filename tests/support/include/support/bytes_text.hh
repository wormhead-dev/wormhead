// SPDX-License-Identifier: GPL-3.0-or-later
// Bytes for the wh-protocol tests: a file's bytes, and bytes written as text.
#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ranges>
#include <string_view>
#include <vector>

namespace wh::protocol::test {

using Bytes = std::vector<std::uint8_t>;

// The whole file; empty when it cannot be read.
inline Bytes load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    Bytes bytes;
    std::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// A number as written, in `base`; 0 when the text is not one.
template <typename T>
T parse_number(std::string_view written, int base = 10) {
    T value{};
    std::from_chars(written.data(), written.data() + written.size(), value, base);
    return value;
}

// Hex bytes separated by spaces, where NxHH stands for N (decimal) copies of
// byte HH: "57 41 3x00" is {0x57, 0x41, 0, 0, 0}.
inline Bytes hex(std::string_view text) {
    Bytes bytes;

    for (const auto token : std::views::split(text, ' ')) {
        std::string_view word(token.begin(), token.end());
        if (word.empty()) {
            continue;
        }

        std::size_t count = 1;

        if (const auto times = word.find('x'); times != std::string_view::npos) {
            count = parse_number<std::size_t>(word.substr(0, times));
            word.remove_prefix(times + 1);
        }

        bytes.insert(bytes.end(), count, parse_number<std::uint8_t>(word, 16));
    }

    return bytes;
}

}  // namespace wh::protocol::test
