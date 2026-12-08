// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::Profile: the 109 cases measured with kernel32, the sections,
// keys and lines it keeps for diagnostics, and RtlCharToInteger.
#include <wh/assets/program/profile.hh>

#include <support/profile_cases.hh>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using wh::assets::Profile;
using wh::assets::ProfileError;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> bytes;

    for (const char character : text) {
        bytes.push_back(std::bit_cast<std::uint8_t>(character));
    }

    return bytes;
}

Profile parse(std::string_view text) {
    auto profile = Profile::parse(bytes_of(text));
    REQUIRE(profile);
    return *profile;
}

}  // namespace

TEST_CASE("profile: GetPrivateProfileIntA as measured", "[profile]") {
    for (const auto& measured : wh::assets::test::PROFILE_INT_CASES) {
        INFO(std::string(measured.file));
        CHECK(std::bit_cast<std::int32_t>(parse(measured.file).get_int("S", "K", -7)) == measured.expected);
    }
}

TEST_CASE("profile: GetPrivateProfileStringA as measured", "[profile]") {
    for (const auto& measured : wh::assets::test::PROFILE_STRING_CASES) {
        INFO(std::string(measured.file));
        CHECK(parse(measured.file).get_string("S", "K", "DEF", measured.buffer_size) == measured.expected);
    }
}

TEST_CASE("profile: names are trimmed and the fallback loses its trailing blanks", "[profile]") {
    const Profile profile = parse("[S]\r\nK=12\r\n");
    CHECK(profile.get_int("S ", " K", -7) == 12);
    CHECK(profile.get_string("S", "J", "  dd  ", 16) == "  dd");
    CHECK(profile.get_string("S", "K", "", 0).empty());
    CHECK(profile.value("S", "K") == "12");
    CHECK_FALSE(profile.value("T", "K"));
    CHECK_FALSE(profile.value("S", "J"));
    CHECK(profile.find_section("s") == profile.sections().data());
    CHECK(profile.find_section("T") == nullptr);
}

TEST_CASE("profile: what it keeps for diagnostics", "[profile]") {
    const Profile profile = parse("K0=1\r\n;comment\r\n[A]\r\nx\r\n K = v \r\nK=w\n\n[ a ]\rJ=2\r\n[B");
    REQUIRE(profile.keys_before_sections().size() == 1);
    CHECK(profile.keys_before_sections()[0].name == "K0");
    REQUIRE(profile.sections().size() == 3);
    const auto& first = profile.sections()[0];
    CHECK(first.name == "A");
    CHECK(first.line == 3);
    REQUIRE(first.keys.size() == 2);
    CHECK(first.keys[0].name == "K");
    CHECK(first.keys[0].value == "v");
    CHECK(first.keys[0].line == 5);
    CHECK(first.keys[1].value == "w");
    CHECK(profile.sections()[1].name == "a");
    CHECK(profile.sections()[1].line == 8);  // a lone LF and a lone CR end a line each
    CHECK(profile.sections()[2].name == "B");
    CHECK(profile.lines_without_equals().size() == 1);
    CHECK(profile.lines_without_equals()[0] == 4);
    // Only the first [A] is searched: J of the second is invisible.
    CHECK_FALSE(profile.value("A", "J"));
}

TEST_CASE("profile: UTF-16 files are refused", "[profile]") {
    const std::vector<std::uint8_t> utf16{0xFF, 0xFE, '[', 0, 'S', 0, ']', 0};
    CHECK(Profile::parse(utf16).error() == ProfileError::UTF16_TEXT);
    CHECK(Profile::parse(std::vector<std::uint8_t>{0xFF}));
    CHECK(Profile::parse(std::vector<std::uint8_t>{0xFF, 'x'}));  // 0xFF alone is no byte order mark
}

TEST_CASE("profile: RtlCharToInteger", "[profile]") {
    CHECK(wh::assets::parse_profile_integer("") == 0);
    CHECK(wh::assets::parse_profile_integer("42") == 42);
    CHECK(wh::assets::parse_profile_integer(" \x80-42") == static_cast<std::uint32_t>(-42));
    CHECK(wh::assets::parse_profile_integer("0x7fffffff") == 0x7FFFFFFF);
    CHECK(wh::assets::parse_profile_integer("0x1A") == 0x1A);
    CHECK(wh::assets::parse_profile_integer("0xab") == 0xAB);
    CHECK(wh::assets::parse_profile_integer("12{") == 12);  // '{' follows 'z'; no digit
    CHECK(wh::assets::parse_profile_integer("0b11") == 3);
    CHECK(wh::assets::parse_profile_integer("0o777") == 0777);
    CHECK(wh::assets::parse_profile_integer("0") == 0);
    CHECK(wh::assets::parse_profile_integer("0z") == 0);
    CHECK(wh::assets::parse_profile_integer("4294967297") == 1);
    CHECK(wh::assets::parse_profile_integer(std::string_view("7\0"
                                                             "8",
                                                             3)) == 7);
}
