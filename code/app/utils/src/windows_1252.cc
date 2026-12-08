// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/utils/windows_1252.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::utils {

namespace {

constexpr std::uint8_t FIRST_PRINTABLE = 0x20;
constexpr std::uint8_t LAST_ASCII = 0x7F;
constexpr std::uint8_t FIRST_TABLED = 0x80;
constexpr std::uint8_t FIRST_LATIN_1 = 0xA0;
constexpr char32_t LAST_LATIN_1 = 0xFF;
constexpr char32_t REPLACEMENT = 0xFFFD;

// 0x80 to 0x9F, where the code page differs from Latin-1; U+FFFD where it
// assigns nothing.
constexpr std::array<char32_t, FIRST_LATIN_1 - FIRST_TABLED> TABLED{
    0x20AC,      REPLACEMENT, 0x201A, 0x0192, 0x201E, 0x2026,      0x2020, 0x2021,  // 0x80
    0x02C6,      0x2030,      0x0160, 0x2039, 0x0152, REPLACEMENT, 0x017D, REPLACEMENT,  // 0x88
    REPLACEMENT, 0x2018,      0x2019, 0x201C, 0x201D, 0x2022,      0x2013, 0x2014,  // 0x90
    0x02DC,      0x2122,      0x0161, 0x203A, 0x0153, REPLACEMENT, 0x017E, 0x0178,  // 0x98
};

char32_t code_point(std::uint8_t byte) {
    if (byte < FIRST_PRINTABLE || byte == LAST_ASCII) {
        return REPLACEMENT;
    }

    if (byte >= FIRST_TABLED && byte < FIRST_LATIN_1) {
        return TABLED[static_cast<std::size_t>(byte - FIRST_TABLED)];
    }

    return byte;
}

constexpr char32_t ONE_UNIT_END = 0x80;
constexpr char32_t TWO_UNITS_END = 0x800;
constexpr unsigned SIX_BITS = 6;
constexpr unsigned TWELVE_BITS = 12;
constexpr char32_t LOW_SIX = 0x3F;
constexpr char32_t TWO_UNIT_LEAD = 0xC0;
constexpr char32_t THREE_UNIT_LEAD = 0xE0;
constexpr char32_t CONTINUATION = 0x80;

// Every code point here is below U+10000.
void append(std::string& text, char32_t point) {
    if (point < ONE_UNIT_END) {
        text.push_back(static_cast<char>(point));
    } else if (point < TWO_UNITS_END) {
        text.push_back(static_cast<char>(TWO_UNIT_LEAD | (point >> SIX_BITS)));
        text.push_back(static_cast<char>(CONTINUATION | (point & LOW_SIX)));
    } else {
        text.push_back(static_cast<char>(THREE_UNIT_LEAD | (point >> TWELVE_BITS)));
        text.push_back(static_cast<char>(CONTINUATION | ((point >> SIX_BITS) & LOW_SIX)));
        text.push_back(static_cast<char>(CONTINUATION | (point & LOW_SIX)));
    }
}

// A lead byte's payload: the low four bits of a three-byte one, the low
// five of a two-byte one.
constexpr char32_t FOUR_BITS = 0x0F;
constexpr char32_t FIVE_BITS = 0x1F;
constexpr char32_t FOUR_UNIT_LEAD = 0xF0;
// The two high bits that mark a continuation byte.
constexpr char32_t CONTINUATION_MASK = 0xC0;

// The next code point of `text` from `at`, which moves past it; none for
// bytes that aren't UTF-8, or a code point of four bytes, which the code
// page has none of.
std::optional<char32_t> next_point(std::string_view text, std::size_t& at) {
    const auto unit = [&text](std::size_t index) -> char32_t { return static_cast<std::uint8_t>(text[index]); };
    const char32_t lead = unit(at);
    std::size_t length = 1;
    char32_t point = lead;
    if (lead >= FOUR_UNIT_LEAD) {
        return std::nullopt;
    }

    if (lead >= THREE_UNIT_LEAD) {
        length = 3;
        point = lead & FOUR_BITS;
    } else if (lead >= TWO_UNIT_LEAD) {
        length = 2;
        point = lead & FIVE_BITS;
    } else if (lead >= CONTINUATION) {
        return std::nullopt;
    }

    if (at + length > text.size()) {
        return std::nullopt;
    }

    for (std::size_t index = at + 1; index < at + length; ++index) {
        if ((unit(index) & CONTINUATION_MASK) != CONTINUATION) {
            return std::nullopt;
        }

        point = (point << SIX_BITS) | (unit(index) & LOW_SIX);
    }

    // A code point in more bytes than it takes isn't UTF-8.
    if ((length == 2 && point < ONE_UNIT_END) || (length == 3 && point < TWO_UNITS_END)) {
        return std::nullopt;
    }

    at += length;
    return point;
}

// The byte the code page has for `point`, none when it has none.
std::optional<std::uint8_t> byte_of(char32_t point) {
    if (point < FIRST_PRINTABLE || point == LAST_ASCII) {
        return std::nullopt;
    }

    if (point < FIRST_TABLED || (point >= FIRST_LATIN_1 && point <= LAST_LATIN_1)) {
        return static_cast<std::uint8_t>(point);
    }

    const auto tabled = std::ranges::find(TABLED, point);
    if (point == REPLACEMENT || tabled == TABLED.end()) {
        return std::nullopt;
    }

    return static_cast<std::uint8_t>(FIRST_TABLED + std::distance(TABLED.begin(), tabled));
}

}  // namespace

std::optional<std::vector<std::uint8_t>> windows_1252_from_utf8(std::string_view text) {
    std::vector<std::uint8_t> bytes;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::optional<std::uint8_t> byte = next_point(text, at).and_then(byte_of);
        if (!byte) {
            return std::nullopt;
        }

        bytes.push_back(*byte);
    }

    return bytes;
}

std::string utf8_from_windows_1252(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) {
        if (byte == 0) {
            break;
        }

        append(text, code_point(byte));
    }

    return text;
}

}  // namespace wh::utils
