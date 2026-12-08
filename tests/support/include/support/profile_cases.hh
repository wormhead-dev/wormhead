// SPDX-License-Identifier: GPL-3.0-or-later
// The profile reader's cases, with what kernel32 gives for each (measured on
// Windows 11 26200).
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string_view>

namespace wh::assets::test {

using namespace std::string_view_literals;

// GetPrivateProfileIntA(file, "S", "K", -7), as a signed value.
struct ProfileIntCase {
    std::string_view file;
    std::int32_t expected = 0;
};

// GetPrivateProfileStringA(file, "S", "K", "DEF", buffer_size).
struct ProfileStringCase {
    std::string_view file;
    std::uint32_t buffer_size = 0;
    std::string_view expected;
};

// clang-format off
inline constexpr std::array<ProfileIntCase, 81> PROFILE_INT_CASES{{
    {"[S]\r\nK=12\r\n"sv, 12},
    {"[S]\r\nK= 12 \r\n"sv, 12},
    {"[S]\r\nK=-12\r\n"sv, -12},
    {"[S]\r\nK=+12\r\n"sv, 12},
    {"[S]\r\nK=0x10\r\n"sv, 16},
    {"[S]\r\nK=0X10\r\n"sv, 0},
    {"[S]\r\nK=010\r\n"sv, 10},
    {"[S]\r\nK=0b101\r\n"sv, 5},
    {"[S]\r\nK=0o17\r\n"sv, 15},
    {"[S]\r\nK=12abc\r\n"sv, 12},
    {"[S]\r\nK=abc\r\n"sv, 0},
    {"[S]\r\nK=\r\n"sv, -7},
    {"[S]\r\nK\r\n"sv, -7},
    {"[S]\r\nK=4294967295\r\n"sv, -1},
    {"[S]\r\nK=4294967296\r\n"sv, 0},
    {"[S]\r\nK=99999999999999999999\r\n"sv, 1661992959},
    {"[S]\r\nK=-2147483648\r\n"sv, std::numeric_limits<std::int32_t>::min()},
    {"[S]\r\nK=- 5\r\n"sv, 0},
    {"[S]\r\nK=\"12\"\r\n"sv, 12},
    {"[S]\r\nK='12'\r\n"sv, 12},
    {"[S]\r\nK=12 ;c\r\n"sv, 12},
    {"[S]\r\nk=12\r\n"sv, 12},
    {"[s]\r\nK=12\r\n"sv, 12},
    {"[S]\nK=12\n"sv, 12},
    {"[S]\rK=12\r"sv, 12},
    {"[S]\r\nK=1\r\nK=2\r\n"sv, 1},
    {"[S]\r\nK=1\r\n[S]\r\nK=2\r\n"sv, 1},
    {"[S]\r\nJ=1\r\n[S]\r\nK=2\r\n"sv, -7},
    {"[ S ]\r\nK=12\r\n"sv, 12},
    {"[S ]\r\nK=12\r\n"sv, 12},
    {"[S]x\r\nK=12\r\n"sv, 12},
    {"[S\r\nK=12\r\n"sv, 12},
    {"  [S]\r\nK=12\r\n"sv, 12},
    {"[S]\r\n\tK\t=\t12\t\r\n"sv, 12},
    {"[S]\r\nK =12\r\n"sv, 12},
    {"[S]\r\n;K=12\r\n"sv, -7},
    {"[S]\r\n K=12\r\n"sv, 12},
    {"\xef\xbb\xbf[S]\r\nK=12\r\n"sv, -7},
    {"[S]\r\nK=1\x00" "2\r\n"sv, 1},
    {"[S]\r\nK=\t\t\r\n"sv, -7},
    {"[S]\r\nK=0x\r\n"sv, 0},
    {"[S]\r\nK=-0x10\r\n"sv, -16},
    {"[S]\r\nK=1234567890123456789012345678901234567890\r\n"sv, -834729262},
    {"[S]\r\nK=0xFFFFFFFF\r\n"sv, -1},
    {"[S]\r\nK=0x1g\r\n"sv, 1},
    {"[S]\r\nK=08\r\n"sv, 8},
    {"[S]\r\nK=1\xa0" "2\r\n"sv, 1},
    {"[S]\r\nK=\xa0" "12\r\n"sv, 12},
    {"[S]\r\nK=\x01" "12\r\n"sv, 12},
    {"[S]\x00junk\r\nK=12\r\n"sv, 12},
    {"[S]\r\n=5\r\nK=12\r\n"sv, 12},
    {"[S]\r\nK==12\r\n"sv, 0},
    {"[S]\r\nK=\"\r\n"sv, 0},
    {"[S]\r\n[T]\r\nK=12\r\n"sv, -7},
    {"K=12\r\n[S]\r\nK=13\r\n"sv, 13},
    {"[S]\r\nK=\x80" "12\r\n"sv, 12},
    {"[S]\r\nK=\"\"\r\n"sv, -7},
    {"[S]\r\nK=\" \"\r\n"sv, 0},
    {"[S]\r\nK=+-5\r\n"sv, 0},
    {"[S]\r\nK=0xAbC\r\n"sv, 2748},
    {"[S]\r\nK=0b2\r\n"sv, 0},
    {"[S]\r\nK=-2147483649\r\n"sv, 2147483647},
    {"[S]\r\nK=\x80-5\r\n"sv, -5},
    {"[S]\r\nK=-\x80" "5\r\n"sv, 0},
    {"[S]\r\nK=\" -5\"\r\n"sv, -5},
    {"[S]\r\nK=-\t5\r\n"sv, 0},
    {"[S]\r\n[K=12\r\n"sv, -7},
    {"[S]K=12\r\n"sv, -7},
    {"[S]\r\nK\r\nK=5\r\n"sv, 5},
    {"[S]\r\nK=\r\nK=5\r\n"sv, -7},
    {"[s]\r\nJ=1\r\n[S]\r\nK=2\r\n"sv, -7},
    {"[ S]\r\nJ=1\r\n[S]\r\nK=2\r\n"sv, -7},
    {"[S\x01]\r\nK=5\r\n"sv, 5},
    {"[S]\r\nK\x01=5\r\n"sv, 5},
    {"[S]\r\n\x00K=5\r\n"sv, 5},
    {"[S]\r\n\xa0K=5\r\n"sv, -7},
    {"[S  \r\nK=12\r\n"sv, 12},
    {"[S]\r\nK=12"sv, 12},
    {""sv, -7},
    {"[S]\r\nK=1\r2\r\n"sv, 1},
    {"[S]\r\nK=777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777777\r\n"sv, 1908874353},
}};

inline constexpr std::array<ProfileStringCase, 28> PROFILE_STRING_CASES{{
    {"[S]\r\nK=abc\r\n"sv, 64, "abc"sv},
    {"[S]\r\nK=  abc  \r\n"sv, 64, "abc"sv},
    {"[S]\r\nK=\"abc\"\r\n"sv, 64, "abc"sv},
    {"[S]\r\nK='abc'\r\n"sv, 64, "abc"sv},
    {"[S]\r\nK=\"abc\r\n"sv, 64, "\"abc"sv},
    {"[S]\r\nK=abc\"\r\n"sv, 64, "abc\""sv},
    {"[S]\r\nK=\"a\"bc\"\r\n"sv, 64, "a\"bc"sv},
    {"[S]\r\nK=\r\n"sv, 64, ""sv},
    {"[S]\r\nK\r\n"sv, 64, "DEF"sv},
    {"[S]\r\n"sv, 64, "DEF"sv},
    {"[S]\r\nK=abc ;x\r\n"sv, 64, "abc ;x"sv},
    {"[S]\r\nK=xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\r\n"sv, 64, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"sv},
    {"[S]\r\nK=\" abc \"\r\n"sv, 64, " abc "sv},
    {"[S]\r\nK='abc\"\r\n"sv, 64, "'abc\""sv},
    {"[S]\r\nK=\"\"\r\n"sv, 64, ""sv},
    {"[S]\r\nK=\"\r\n"sv, 64, "\""sv},
    {"[S]\r\nK=a\tb\r\n"sv, 64, "a\tb"sv},
    {"[S]\r\nK=ab\x00" "cd\r\n"sv, 64, "ab\x00" "cd"sv},
    {"[S]\r\nK=abcdef\r\n"sv, 4, "abc"sv},
    {"[S]\r\n"sv, 4, "DEF"sv},
    {"[S]\r\nK=ab\xa0\r\n"sv, 64, "ab\xa0"sv},
    {"[S]\r\nK=\xa0" "ab\r\n"sv, 64, "\xa0" "ab"sv},
    {"[S]\r\nK=ab\x1a\r\n"sv, 64, "ab"sv},
    {"[S]\r\nK=abc\r\n"sv, 1, ""sv},
    {"[S]\r\nK=abc\r\n"sv, 2, "a"sv},
    {"[S]\r\nK=\"abcdef\"\r\n"sv, 4, "abc"sv},
    {"[S]\r\nK=\t \r\n"sv, 64, ""sv},
    {"[S]\r\nK=ab\\\r\ncd\r\n"sv, 64, "ab\\"sv},
}};
// clang-format on

}  // namespace wh::assets::test
