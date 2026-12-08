// SPDX-License-Identifier: GPL-3.0-or-later
#include <wire_text.hh>

#include <wh/utils/windows_1252.hh>

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace wh::wormnet {

namespace {

constexpr std::uint8_t NO_BREAK_SPACE = 0xA0;
constexpr char NO_CHARACTER = '?';

// How many bytes the UTF-8 character that starts with `first` has: what its
// high bits say, or one for a byte that starts none.
std::size_t character_size(char first) {
    constexpr std::uint8_t TWO = 0xC0;
    constexpr std::uint8_t THREE = 0xE0;
    constexpr std::uint8_t FOUR = 0xF0;
    constexpr std::uint8_t NONE = 0xF8;
    const auto byte = static_cast<std::uint8_t>(first);
    if (byte < TWO || byte >= NONE) {
        return 1;
    }
    if (byte < THREE) {
        return 2;
    }
    return byte < FOUR ? 3 : 4;
}

// The UTF-8 character `text` starts with: as many bytes as its first one
// says, or the ones before the first that goes on no character.
std::string_view first_character(std::string_view text) {
    constexpr std::uint8_t GOES_ON = 0x80;
    constexpr std::uint8_t GOES_ON_BITS = 0xC0;
    const std::size_t most = std::min(character_size(text.front()), text.size());
    std::size_t size = 1;
    while (size < most && (static_cast<std::uint8_t>(text[size]) & GOES_ON_BITS) == GOES_ON) {
        ++size;
    }
    return text.substr(0, size);
}

}  // namespace

std::string utf8_from_wire(std::string_view text) {
    std::vector<std::uint8_t> bytes = bytes_of(text);
    std::ranges::replace(bytes, NO_BREAK_SPACE, std::uint8_t{' '});
    return utils::utf8_from_windows_1252(bytes);
}

std::string wire_from_utf8(std::string_view text) {
    std::string bytes;
    while (!text.empty()) {
        const std::string_view character = first_character(text);
        if (const auto converted = utils::windows_1252_from_utf8(character)) {
            std::ranges::transform(*converted, std::back_inserter(bytes),
                                   [](std::uint8_t byte) { return static_cast<char>(byte); });
        } else {
            bytes.push_back(NO_CHARACTER);
        }
        text.remove_prefix(character.size());
    }
    return bytes;
}

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

}  // namespace wh::wormnet
