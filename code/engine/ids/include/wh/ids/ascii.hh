// SPDX-License-Identifier: GPL-3.0-or-later
// Text compared as WA.exe and Windows compare file names, profile keys and
// control names (_stricmp in the C locale): ASCII letters fold to lower case,
// every other byte stays as it is.
#pragma once

#include <algorithm>
#include <string>
#include <string_view>

namespace wh::ids {

[[nodiscard]] constexpr char ascii_lower(char letter) {
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
}

[[nodiscard]] constexpr bool ascii_letter(char letter) {
    return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}

[[nodiscard]] constexpr std::string ascii_lowered(std::string_view text) {
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(), ascii_lower);
    return lowered;
}

[[nodiscard]] constexpr bool equal_ignoring_case(std::string_view first, std::string_view second) {
    return std::ranges::equal(first, second, {}, ascii_lower, ascii_lower);
}

[[nodiscard]] constexpr bool less_ignoring_case(std::string_view first, std::string_view second) {
    return std::ranges::lexicographical_compare(first, second, {}, ascii_lower, ascii_lower);
}

[[nodiscard]] constexpr bool starts_with_ignoring_case(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && equal_ignoring_case(text.substr(0, prefix.size()), prefix);
}

[[nodiscard]] constexpr bool ends_with_ignoring_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && equal_ignoring_case(text.substr(text.size() - suffix.size()), suffix);
}

}  // namespace wh::ids
