// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/files/file_name.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/ids/ascii.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace wh::game {

namespace {

// The characters no name takes: control characters and those no Windows
// file name takes.
constexpr unsigned char FIRST_PRINTABLE = ' ';
constexpr unsigned char DELETE = 0x7F;
constexpr std::string_view NOT_IN_NAMES = "\\/:*?\"<>|";
// The bytes that carry on a UTF-8 character after its first.
constexpr unsigned char CARRY_MASK = 0xC0;
constexpr unsigned char CARRY = 0x80;
// What WA's lists leave out of a name.
constexpr std::string_view NOT_LISTED = "<>\\";

// The names Windows keeps for devices, with or without an extension.
constexpr std::array<std::string_view, 24> DEVICES{
    "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",   "COM8",
    "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9", "CONIN$", "CONOUT$",
};

// How many characters the UTF-8 `text` holds.
std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char unit) { return (static_cast<unsigned char>(unit) & CARRY_MASK) != CARRY; }));
}

}  // namespace

std::expected<std::string, FileNameError> typed_file_name(std::string_view typed,
                                                          std::span<const std::string_view> extensions,
                                                          std::size_t most) {
    const std::size_t first = typed.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return std::unexpected(FileNameError::EMPTY);
    }

    std::string_view name = typed.substr(first, typed.find_last_not_of(' ') - first + 1);
    for (const std::string_view extension : extensions) {
        if (ids::ends_with_ignoring_case(name, extension)) {
            name.remove_suffix(extension.size());
            break;
        }
    }

    if (name.empty()) {
        return std::unexpected(FileNameError::EMPTY);
    }

    if (std::ranges::any_of(name, [](char letter) {
            const auto unit = static_cast<unsigned char>(letter);
            return unit < FIRST_PRINTABLE || unit == DELETE || NOT_IN_NAMES.contains(letter);
        })) {
        return std::unexpected(FileNameError::CHARACTER);
    }

    if (characters(name) > most) {
        return std::unexpected(FileNameError::TOO_LONG);
    }

    const std::string_view stem = name.substr(0, name.find('.'));
    if (std::ranges::any_of(DEVICES,
                            [stem](std::string_view device) { return ids::equal_ignoring_case(stem, device); })) {
        return std::unexpected(FileNameError::DEVICE);
    }

    auto narrow = filesystem::narrow_file_name(name);
    if (!narrow) {
        return std::unexpected(FileNameError::CODE_PAGE);
    }

    return std::move(*narrow);
}

bool listed_name(std::string_view name) { return name.find_first_of(NOT_LISTED) == std::string_view::npos; }

}  // namespace wh::game
