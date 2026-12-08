// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/rounds/recording_name.hh>

#include <files/write_failure.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/utils/windows_1252.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// The kind's text for each kind, in its order.
constexpr std::array<std::string_view, 2> KIND_TEXT{"Offline", "Online"};
constexpr std::string_view KIND_END = "] ";
constexpr std::string_view EXTENSION = ".WAgame";
constexpr std::string_view BETWEEN_PARTICIPANTS = ", ";
constexpr std::uint8_t IN_PLACE = '_';
// The bytes WA.exe puts '_' in place of: the control bytes, those
// Windows-1252's row of the translate table makes '?', and those no file name
// takes.
constexpr std::uint8_t FIRST_PRINTABLE = 0x20;
constexpr std::uint8_t DELETE = 0x7F;
constexpr std::uint8_t FIRST_UNKEPT = 0x80;
constexpr std::uint8_t LAST_UNKEPT = 0x9E;
constexpr std::uint8_t CENT = 0xA2;
constexpr std::uint8_t FIRST_UNKEPT_SIGN = 0xA4;
constexpr std::uint8_t LAST_UNKEPT_SIGN = 0xBE;
constexpr std::string_view NOT_IN_NAMES = "\"><|*?:\\/";

bool kept(std::uint8_t byte) {
    if (byte < FIRST_PRINTABLE || (byte >= FIRST_UNKEPT && byte <= LAST_UNKEPT) || byte == CENT ||
        (byte >= FIRST_UNKEPT_SIGN && byte <= LAST_UNKEPT_SIGN)) {
        return false;
    }

    return !NOT_IN_NAMES.contains(static_cast<char>(byte));
}

constexpr std::int64_t SECONDS_A_MINUTE = 60;
constexpr std::int64_t SECONDS_AN_HOUR = 60 * SECONDS_A_MINUTE;
constexpr std::int64_t SECONDS_A_DAY = 24 * SECONDS_AN_HOUR;
constexpr std::int64_t FIRST_YEAR = 1970;
constexpr std::int64_t MONTHS = 12;
// The Gregorian calendar repeats every 400 years, which are this many days.
constexpr std::int64_t CYCLE_YEARS = 400;
constexpr std::int64_t CYCLE_DAYS = 146'097;
constexpr std::array<std::int64_t, MONTHS> MONTH_DAYS{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
constexpr std::int64_t LEAP_MONTH = 1;

// A moment's date and time of day in UTC.
struct UtcFields {
    std::int64_t year = FIRST_YEAR;
    std::int64_t month = 1;
    std::int64_t day = 1;
    std::int64_t hour = 0;
    std::int64_t minute = 0;
    std::int64_t second = 0;
};

bool leap(std::int64_t year) {
    constexpr std::int64_t EVERY_FOURTH = 4;
    constexpr std::int64_t CENTURY = 100;
    return (year % EVERY_FOURTH == 0 && year % CENTURY != 0) || year % CYCLE_YEARS == 0;
}

std::int64_t year_days(std::int64_t year) {
    constexpr std::int64_t YEAR_DAYS = 365;
    return leap(year) ? YEAR_DAYS + 1 : YEAR_DAYS;
}

// The UTC date and time `seconds` after 1970 began, as gmtime gives them.
UtcFields utc_fields(std::int64_t seconds) {
    std::int64_t days = seconds / SECONDS_A_DAY;
    std::int64_t in_day = seconds % SECONDS_A_DAY;
    if (in_day < 0) {
        in_day += SECONDS_A_DAY;
        --days;
    }

    UtcFields fields{.hour = in_day / SECONDS_AN_HOUR,
                     .minute = in_day % SECONDS_AN_HOUR / SECONDS_A_MINUTE,
                     .second = in_day % SECONDS_A_MINUTE};
    std::int64_t cycles = days / CYCLE_DAYS;
    days %= CYCLE_DAYS;
    if (days < 0) {
        days += CYCLE_DAYS;
        --cycles;
    }

    fields.year += cycles * CYCLE_YEARS;
    while (days >= year_days(fields.year)) {
        days -= year_days(fields.year);
        ++fields.year;
    }

    std::int64_t month = 0;
    for (; month < MONTHS; ++month) {
        const std::int64_t month_days =
            MONTH_DAYS.at(static_cast<std::size_t>(month)) + (month == LEAP_MONTH && leap(fields.year) ? 1 : 0);
        if (days < month_days) {
            break;
        }

        days -= month_days;
    }

    fields.month = month + 1;
    fields.day = days + 1;
    return fields;
}

// `text`'s bytes after `name`'s.
void append(std::vector<std::uint8_t>& name, std::string_view text) {
    std::ranges::transform(text, std::back_inserter(name), [](char unit) { return static_cast<std::uint8_t>(unit); });
}

// Where the recording named `name` (UTF-8) is or would be in `folder`.
std::optional<std::filesystem::path> recording_path(const filesystem::GameFolder& folder, std::string_view name) {
    const auto narrow = filesystem::narrow_file_name(name);
    if (!narrow) {
        return std::nullopt;
    }

    return folder.path_of(std::format("{}\\{}", RECORDINGS_FOLDER, *narrow), false);
}

}  // namespace

std::string recording_name(std::int64_t started, RecordingKind kind,
                           std::span<const std::vector<std::uint8_t>> participants, std::int32_t round) {
    const UtcFields at = utc_fields(started);
    const std::string stamp = std::format("{:04}-{:02}-{:02} {:02}.{:02}.{:02} [{}", at.year, at.month, at.day, at.hour,
                                          at.minute, at.second, KIND_TEXT.at(std::to_underlying(kind)));
    std::vector<std::uint8_t> name;
    append(name, stamp);
    // Where the round's tag goes: sprintf puts it in after the mapping.
    const std::size_t tag_at = name.size();
    append(name, KIND_END);
    for (std::size_t index = 0; index < participants.size(); ++index) {
        if (index != 0) {
            append(name, BETWEEN_PARTICIPANTS);
        }

        name.insert(name.end(), participants[index].begin(), participants[index].end());
    }

    append(name, EXTENSION);
    for (std::uint8_t& byte : name) {
        if (!kept(byte)) {
            byte = IN_PLACE;
        }
    }

    if (round > 0) {
        std::vector<std::uint8_t> tag;
        append(tag, std::format(" Round {}", round));
        name.insert(std::next(name.begin(), static_cast<std::ptrdiff_t>(tag_at)), tag.begin(), tag.end());
    }

    std::string text;
    for (const std::uint8_t byte : name) {
        // DEL is kept as it is: the text conversion, which is for showing
        // text, would make it U+FFFD.
        if (byte == DELETE) {
            text.push_back(static_cast<char>(byte));
        } else {
            text += utils::utf8_from_windows_1252(std::span(&byte, 1));
        }
    }

    return text;
}

std::expected<void, std::string> name_first_round(const std::filesystem::path& game_folder,
                                                  const SavedRecording& first) {
    if (!first.first_round_name) {
        return std::unexpected(std::format("{} isn't a match's first round", first.name));
    }

    const filesystem::GameFolder folder(game_folder);
    const auto from = recording_path(folder, first.name);
    const auto to = recording_path(folder, *first.first_round_name);
    if (!from || !to) {
        return std::unexpected(std::format("the system can't name a file \"{}\"", *first.first_round_name));
    }

    std::error_code error;
    std::filesystem::rename(*from, *to, error);
    if (error) {
        return std::unexpected(write_failure(first.name, "renamed", error));
    }

    return {};
}

}  // namespace wh::game
