// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/program/profile.hh>

#include <wh/ids/ascii.hh>

#include <algorithm>
#include <bit>
#include <utility>

namespace wh::assets {

namespace {

constexpr char COMMENT_MARKER = ';';
constexpr char SECTION_OPEN = '[';
constexpr char SECTION_CLOSE = ']';
constexpr char KEY_SEPARATOR = '=';
constexpr char CARRIAGE_RETURN = '\r';
constexpr char LINE_FEED = '\n';

// Line starts, names and values are trimmed of bytes 0x00..0x20.
bool is_blank(char character) { return static_cast<unsigned char>(character) <= 0x20; }

std::string_view trim_end(std::string_view text) {
    while (!text.empty() && is_blank(text.back())) {
        text.remove_suffix(1);
    }

    return text;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && is_blank(text.front())) {
        text.remove_prefix(1);
    }

    return trim_end(text);
}

bool is_quote(char character) { return character == '"' || character == '\''; }

int digit_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }

    if (character >= 'A' && character <= 'Z') {
        return character - 'A' + 10;
    }

    if (character >= 'a' && character <= 'z') {
        return character - 'a' + 10;
    }

    return -1;
}

}  // namespace

std::expected<Profile, ProfileError> Profile::parse(std::span<const std::uint8_t> bytes) {
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        return std::unexpected(ProfileError::UTF16_TEXT);
    }

    std::string text(bytes.size(), '\0');
    std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return std::bit_cast<char>(byte); });

    Profile profile;
    std::uint32_t line_number = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find_first_of("\r\n", at), text.size());
        const std::string_view line = std::string_view(text).substr(at, end - at);
        ++line_number;
        // CR LF ends one line; a lone CR or LF ends one too.
        at = end + 1;

        if (end < text.size() && text[end] == CARRIAGE_RETURN && at < text.size() && text[at] == LINE_FEED) {
            ++at;
        }

        std::size_t start = 0;
        while (start < line.size() && is_blank(line[start])) {
            ++start;
        }

        if (start == line.size() || line[start] == COMMENT_MARKER) {
            continue;
        }

        if (line[start] == SECTION_OPEN) {
            const std::size_t close = line.find(SECTION_CLOSE, start + 1);
            const std::size_t name_end = close == std::string_view::npos ? line.size() : close;
            profile.sections_.push_back(ProfileSection{
                .name = std::string(trim(line.substr(start + 1, name_end - start - 1))), .line = line_number});
            continue;
        }

        const std::size_t separator = line.find(KEY_SEPARATOR, start);
        if (separator == std::string_view::npos) {
            profile.lines_without_equals_.push_back(line_number);
            continue;
        }

        ProfileKey key{.name = std::string(trim_end(line.substr(start, separator - start))),
                       .value = std::string(trim(line.substr(separator + 1))),
                       .line = line_number};

        if (profile.sections_.empty()) {
            profile.keys_before_sections_.push_back(std::move(key));
        } else {
            profile.sections_.back().keys.push_back(std::move(key));
        }
    }

    return profile;
}

const ProfileSection* Profile::find_section(std::string_view name) const {
    const std::string_view wanted = trim(name);
    const auto found = std::ranges::find_if(
        sections_, [wanted](const ProfileSection& section) { return ids::equal_ignoring_case(section.name, wanted); });
    return found == sections_.end() ? nullptr : &*found;
}

std::optional<std::string_view> Profile::value(std::string_view section, std::string_view key) const {
    const ProfileSection* const found = find_section(section);
    if (found == nullptr) {
        return std::nullopt;
    }

    const std::string_view wanted = trim(key);
    const auto entry = std::ranges::find_if(found->keys, [wanted](const ProfileKey& candidate) {
        return ids::equal_ignoring_case(candidate.name, wanted);
    });
    if (entry == found->keys.end()) {
        return std::nullopt;
    }

    return entry->value;
}

std::string Profile::get_string(std::string_view section, std::string_view key, std::string_view fallback,
                                std::uint32_t buffer_size) const {
    std::string_view text = trim_end(fallback);

    if (const auto stored = value(section, key)) {
        text = *stored;

        if (text.size() >= 2 && is_quote(text.front()) && text.front() == text.back()) {
            text = text.substr(1, text.size() - 2);
        }
    }

    if (buffer_size == 0) {
        return {};
    }

    return std::string(text.substr(0, buffer_size - 1));
}

std::uint32_t Profile::get_int(std::string_view section, std::string_view key, std::int32_t fallback) const {
    const std::string text = get_string(section, key, {}, PROFILE_INT_BUFFER);
    if (text.empty()) {
        return std::bit_cast<std::uint32_t>(fallback);
    }

    return parse_profile_integer(text);
}

// RtlCharToInteger with base 0
std::uint32_t parse_profile_integer(std::string_view text) {
    text = text.substr(0, text.find('\0'));
    std::size_t at = 0;

    // Bytes whose signed value is at most ' ': 0x00..0x20 and 0x80..0xFF.
    while (at < text.size() && static_cast<signed char>(text[at]) <= ' ') {
        ++at;
    }

    bool negative = false;

    if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
        negative = text[at] == '-';
        ++at;
    }

    std::uint32_t base = 10;

    if (at + 1 < text.size() && text[at] == '0') {
        switch (text[at + 1]) {
        case 'x':
            base = 16;
            break;
        case 'o':
            base = 8;
            break;
        case 'b':
            base = 2;
            break;
        default:
            break;
        }

        if (base != 10) {
            at += 2;
        }
    }

    std::uint32_t value = 0;

    for (; at < text.size(); ++at) {
        const int digit = digit_value(text[at]);
        if (digit < 0 || static_cast<std::uint32_t>(digit) >= base) {
            break;
        }

        value = value * base + static_cast<std::uint32_t>(digit);
    }

    return negative ? 0U - value : value;
}

}  // namespace wh::assets
