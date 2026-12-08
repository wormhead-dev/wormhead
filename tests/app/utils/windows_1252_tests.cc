// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/utils/windows_1252.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

using wh::utils::utf8_from_windows_1252;
using wh::utils::windows_1252_from_utf8;

namespace {

std::string text_of(const std::vector<std::uint8_t>& bytes) { return utf8_from_windows_1252(bytes); }

}  // namespace

TEST_CASE("WA's Windows-1252 text reads as UTF-8", "[app]") {
    CHECK(text_of({'1', '-', 'U', 'P'}) == "1-UP");
    // Latin-1's letters, one and two bytes in UTF-8.
    CHECK(text_of({'B', 0xF3, 'b', 'r'}) ==
          "B\xC3\xB3"
          "br");
    CHECK(text_of({0xA0}) == "\xC2\xA0");
    CHECK(text_of({0xFF}) == "\xC3\xBF");
    // The code page's own letters at 0x80 to 0x9F.
    CHECK(text_of({0x80}) == "\xE2\x82\xAC");
    CHECK(text_of({0x84, 0x85}) == "\xE2\x80\x9E\xE2\x80\xA6");
    CHECK(text_of({0x8A, 0x9F}) == "\xC5\xA0\xC5\xB8");
}

TEST_CASE("the text ends at the first NUL", "[app]") {
    const std::array<std::uint8_t, 6> name{'C', 'P', 'U', 0, 'x', 'y'};

    CHECK(utf8_from_windows_1252(name) == "CPU");
    CHECK(utf8_from_windows_1252(std::span<const std::uint8_t>{}).empty());
    CHECK(text_of({0, 'A'}).empty());
}

TEST_CASE("control bytes and unassigned ones are U+FFFD", "[app]") {
    const std::string replacement = "\xEF\xBF\xBD";

    CHECK(text_of({0x01}) == replacement);
    CHECK(text_of({0x1F, 'A'}) == replacement + "A");
    CHECK(text_of({0x7F}) == replacement);
    const std::array<std::uint8_t, 5> unassigned_bytes{0x81, 0x8D, 0x8F, 0x90, 0x9D};
    for (const std::uint8_t unassigned : unassigned_bytes) {
        CHECK(text_of({unassigned}) == replacement);
    }
}

TEST_CASE("UTF-8 text typed in is WA's Windows-1252 bytes", "[app]") {
    using Bytes = std::vector<std::uint8_t>;
    CHECK(windows_1252_from_utf8("1-UP") == Bytes{'1', '-', 'U', 'P'});
    CHECK(windows_1252_from_utf8("") == Bytes{});
    CHECK(windows_1252_from_utf8("B\xC3\xB3"
                                 "br") == Bytes{'B', 0xF3, 'b', 'r'});
    CHECK(windows_1252_from_utf8("\xC2\xA0\xC3\xBF") == Bytes{0xA0, 0xFF});
    CHECK(windows_1252_from_utf8("\xE2\x82\xAC\xC5\xB8") == Bytes{0x80, 0x9F});

    // Every byte the code page assigns reads back as itself.
    for (int byte = 0x20; byte <= 0xFF; ++byte) {
        const Bytes one{static_cast<std::uint8_t>(byte)};
        const std::string text = utf8_from_windows_1252(one);
        if (text != "\xEF\xBF\xBD") {
            CHECK(windows_1252_from_utf8(text) == one);
        }
    }
}

TEST_CASE("text the code page can't hold, or that isn't UTF-8, has no bytes", "[app]") {
    // A letter it doesn't have, one of four bytes, a control character and
    // the replacement character.
    CHECK_FALSE(windows_1252_from_utf8("\xC4\x85"));
    CHECK_FALSE(windows_1252_from_utf8("\xF0\x9F\x90\x9B"));
    CHECK_FALSE(windows_1252_from_utf8("a\tb"));
    CHECK_FALSE(windows_1252_from_utf8("\x7F"));
    CHECK_FALSE(windows_1252_from_utf8("\xEF\xBF\xBD"));
    // C1 controls, which the code page puts letters in place of.
    CHECK_FALSE(windows_1252_from_utf8("\xC2\x81"));
    // Cut short, a stray continuation, and one that doesn't continue.
    CHECK_FALSE(windows_1252_from_utf8("\xC3"));
    CHECK_FALSE(windows_1252_from_utf8("\x80"));
    CHECK_FALSE(windows_1252_from_utf8("\xC3\x41"));
    // A letter in more bytes than it takes.
    CHECK_FALSE(windows_1252_from_utf8("\xC1\x81"));
    CHECK_FALSE(windows_1252_from_utf8("\xE0\x81\x81"));
}
