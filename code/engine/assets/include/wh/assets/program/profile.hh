// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::profile -- the Windows profile ("INI") reader, as kernel32's
// GetPrivateProfileIntA and GetPrivateProfileStringA behave on an ANSI file.
// WA.exe reads its mission files only through those two calls (163 of them),
// so their rules are the format's. Measured on Windows 11 (build 26200) with
// synthetic files and compared with kernel32 on every read of every retail
// mission file (docs/formats/assets/missions.md 4):
//   - every CR and every LF ends a line; NUL and Ctrl-Z are ordinary bytes;
//   - a line's leading bytes 0x00..0x20 are skipped; empty lines are ignored;
//   - a line starting with ';' is a comment ('#' is not);
//   - a line starting with '[' is a section: its name runs to the first ']'
//     or the end of the line, blanks trimmed; the rest of the line is ignored;
//   - another line with '=' is a key: the name before the first '=' (trailing
//     blanks trimmed), the value after it (blanks trimmed both sides); a line
//     without '=' is ignored; keys before the first section belong to none;
//   - names compare case-insensitively for ASCII letters only; only the
//     FIRST section of a name is searched, and in it the FIRST key.
// A file starting with the UTF-16 byte order mark is read by Windows as
// UTF-16; this reader refuses it.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

// GetPrivateProfileIntA's buffer: it parses the first 255 characters.
inline constexpr std::uint32_t PROFILE_INT_BUFFER = 256;

enum class ProfileError : std::uint8_t {
    UTF16_TEXT,  // starts FF FE: Windows reads it as UTF-16
};

struct ProfileKey {
    std::string name{};
    std::string value{};    // trimmed; quotes kept
    std::uint32_t line = 0;  // 1-based, a CR LF pair counting once
};

struct ProfileSection {
    std::string name{};
    std::vector<ProfileKey> keys{};  // in file order, repeated names included
    std::uint32_t line = 0;
};

class Profile {
public:
    // Splits the lines into sections and keys; any other bytes are accepted.
    [[nodiscard]] static std::expected<Profile, ProfileError> parse(std::span<const std::uint8_t> bytes);

    // The first section of that name, the only one Windows searches.
    [[nodiscard]] const ProfileSection* find_section(std::string_view name) const;
    // The trimmed value of the first key of that name in that section,
    // quotes kept; nothing when either is missing.
    [[nodiscard]] std::optional<std::string_view> value(std::string_view section, std::string_view key) const;
    // GetPrivateProfileStringA(section, key, fallback, buffer, buffer_size):
    // the value without one pair of matching quotes, or the fallback without
    // its trailing blanks; at most buffer_size - 1 bytes.
    [[nodiscard]] std::string get_string(std::string_view section, std::string_view key, std::string_view fallback,
                                         std::uint32_t buffer_size) const;
    // GetPrivateProfileIntA(section, key, fallback): the fallback when the
    // key is missing or its value empty, else parse_profile_integer.
    [[nodiscard]] std::uint32_t get_int(std::string_view section, std::string_view key, std::int32_t fallback) const;

    [[nodiscard]] std::span<const ProfileSection> sections() const { return sections_; }

    [[nodiscard]] std::span<const ProfileKey> keys_before_sections() const { return keys_before_sections_; }

    // Lines that are neither empty, a comment, a section nor a key.
    [[nodiscard]] std::span<const std::uint32_t> lines_without_equals() const { return lines_without_equals_; }

private:
    std::vector<ProfileSection> sections_;
    std::vector<ProfileKey> keys_before_sections_;
    std::vector<std::uint32_t> lines_without_equals_;
};

// RtlCharToInteger(text, 0), as GetPrivateProfileIntA applies it: up to the
// first NUL; bytes 0x00..0x20 and 0x80..0xFF skipped first (CHAR is signed);
// one '+' or '-'; "0x", "0o" or "0b" (lower case only) for bases 16, 8, 2,
// else base 10; digits up to the first that is not one; modulo 2^32.
[[nodiscard]] std::uint32_t parse_profile_integer(std::string_view text);

}  // namespace wh::assets
