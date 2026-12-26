// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/schemes/user_schemes.hh>

#include <files/write_failure.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/ids/ascii.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

constexpr std::string_view EXTENSION = ".wsc";
constexpr std::string_view RULES_EXTENSION = ".wscx";
// Well above the largest valid version 1 rules block (72 bytes), so an
// oversized .wscx file is rejected rather than parsed.
constexpr std::size_t MOST_RULES_BYTES = 4096;

// "{{NN}} " WA's export of its built-in number NN starts with, the numbers
// its box takes for built-ins.
constexpr std::string_view EXPORT_OPEN = "{{";
constexpr std::string_view EXPORT_CLOSE = "}}";
constexpr std::size_t EXPORT_DIGITS = 2;
constexpr int FIRST_EXPORT = 1;
constexpr int LAST_EXPORT = 13;
constexpr int DECIMAL = 10;

// Whether `name` starts as WA's export of a built-in its box lists does.
bool builtin_export(std::string_view name) {
    if (!name.starts_with(EXPORT_OPEN)) {
        return false;
    }

    const std::string_view rest = name.substr(EXPORT_OPEN.size());
    if (rest.size() < EXPORT_DIGITS + EXPORT_CLOSE.size() || !rest.substr(EXPORT_DIGITS).starts_with(EXPORT_CLOSE)) {
        return false;
    }

    int number = 0;
    for (const char digit : rest.substr(0, EXPORT_DIGITS)) {
        if (digit < '0' || digit > '9') {
            return false;
        }

        number = number * DECIMAL + (digit - '0');
    }

    return number >= FIRST_EXPORT && number <= LAST_EXPORT;
}

std::string relative_path(std::string_view name, std::string_view extension) {
    return std::format("{}\\{}{}", USER_SCHEMES, name, extension);
}

// The file's path to tell the player, in UTF-8.
std::string shown_path(std::string_view name, std::string_view extension) {
    const std::string relative = relative_path(name, extension);
    return filesystem::utf8_file_name(relative).value_or(relative);
}

bool has_entry(std::span<const std::string> entries, std::string_view name, std::string_view extension) {
    std::string target(name);
    target += extension;
    return std::ranges::any_of(entries,
                               [&target](const std::string& entry) { return ids::equal_ignoring_case(entry, target); });
}

std::string_view error_text(assets::SchemeError error) {
    switch (error) {
    case assets::SchemeError::TRUNCATED_HEADER:
    case assets::SchemeError::TRUNCATED_BODY:
        return "it is cut short";
    case assets::SchemeError::BAD_MAGIC:
        return "it isn't a scheme file";
    case assets::SchemeError::UNKNOWN_VERSION:
        return "a newer version of the game wrote it";
    case assets::SchemeError::INVALID_EXTENDED_OPTIONS:
        return "an option in it is out of its range";
    case assets::SchemeError::TRAILING_BYTES:
        break;
    }

    return "it holds more than a scheme";
}

std::string_view rules_error_text(assets::RulesProblem error) {
    switch (error) {
    case assets::RulesProblem::EMPTY:
        return "it is empty";
    case assets::RulesProblem::OTHER_VERSION:
        return "it uses an unsupported rules version";
    case assets::RulesProblem::UNKNOWN_RULE:
        return "it holds a rule this version doesn't know";
    case assets::RulesProblem::TWICE:
        return "a rule appears in it twice";
    case assets::RulesProblem::CUT_SHORT:
        return "it is cut short";
    case assets::RulesProblem::WRONG_LENGTH:
        return "a rule in it has the wrong length";
    case assets::RulesProblem::OUT_OF_RANGE:
        break;
    }

    return "a rule in it is out of its range";
}

std::expected<assets::WormheadRules, std::string> read_rules_file(const filesystem::GameFolder& folder,
                                                                  std::string_view name) {
    const auto bytes = folder.read(relative_path(name, RULES_EXTENSION));
    if (!bytes) {
        return std::unexpected(std::format("{} can't be read", shown_path(name, RULES_EXTENSION)));
    }

    if (bytes->size() > MOST_RULES_BYTES) {
        return std::unexpected(std::format("{} can't be read: it is too large", shown_path(name, RULES_EXTENSION)));
    }

    const auto rules = assets::read_wormhead_rules(*bytes);
    if (!rules) {
        return std::unexpected(
            std::format("{} can't be read: {}", shown_path(name, RULES_EXTENSION), rules_error_text(rules.error())));
    }

    return *rules;
}

std::expected<MatchScheme, std::string> read_scheme_file(const filesystem::GameFolder& folder, std::string_view name,
                                                         bool has_rules_file) {
    const auto bytes = folder.read(relative_path(name, EXTENSION));
    if (!bytes) {
        return std::unexpected(std::format("{} can't be read", shown_path(name, EXTENSION)));
    }

    const auto read = assets::read_scheme(*bytes);
    if (!read) {
        return std::unexpected(
            std::format("{} can't be read: {}", shown_path(name, EXTENSION), error_text(read.error().error)));
    }

    assets::WormheadRules rules;
    if (has_rules_file) {
        const auto read_rules = read_rules_file(folder, name);
        if (!read_rules) {
            return std::unexpected(read_rules.error());
        }

        rules = *read_rules;
    }

    return MatchScheme::from_file(std::string(name), read->body.bytes, rules);
}

std::expected<void, std::string> remove_rules_file(const filesystem::GameFolder& folder, std::string_view name) {
    const auto removed = folder.remove(relative_path(name, RULES_EXTENSION));
    if (!removed && removed.error() != std::errc::no_such_file_or_directory) {
        return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "deleted", removed.error()));
    }

    return {};
}

}  // namespace

std::vector<UserScheme> read_user_schemes(const std::filesystem::path& game_folder) {
    const filesystem::GameFolder folder(game_folder);
    const std::vector<std::string> entries = folder.entries(USER_SCHEMES, filesystem::EntryKind::FILES);
    std::vector<UserScheme> schemes;
    for (const std::string& entry : entries) {
        if (!ids::ends_with_ignoring_case(entry, EXTENSION) || !listed_name(entry) || builtin_export(entry)) {
            continue;
        }

        std::string name = entry.substr(0, entry.size() - EXTENSION.size());
        auto scheme = read_scheme_file(folder, name, has_entry(entries, name, RULES_EXTENSION));
        schemes.push_back(UserScheme{.file = std::move(name), .scheme = std::move(scheme)});
    }

    return schemes;
}

std::expected<std::string, SchemeNameError> user_scheme_name(std::string_view typed) {
    auto name = typed_file_name(typed, std::span(&EXTENSION, 1), MOST_SCHEME_NAME);
    if (!name) {
        switch (name.error()) {
        case FileNameError::EMPTY:
            return std::unexpected(SchemeNameError::EMPTY);
        case FileNameError::TOO_LONG:
            return std::unexpected(SchemeNameError::TOO_LONG);
        case FileNameError::CHARACTER:
            return std::unexpected(SchemeNameError::CHARACTER);
        case FileNameError::DEVICE:
            return std::unexpected(SchemeNameError::DEVICE);
        case FileNameError::CODE_PAGE:
            break;
        }

        return std::unexpected(SchemeNameError::CODE_PAGE);
    }

    if (builtin_export(*name)) {
        return std::unexpected(SchemeNameError::BUILTIN);
    }

    return std::move(*name);
}

bool has_user_scheme(const std::filesystem::path& game_folder, std::string_view name) {
    return filesystem::GameFolder(game_folder).read(relative_path(name, EXTENSION)).has_value();
}

std::expected<void, std::string> save_user_scheme(const std::filesystem::path& game_folder, std::string_view name,
                                                  const MatchScheme& scheme) {
    std::optional<std::vector<std::uint8_t>> rules_file;
    if (scheme.has_wormhead_rules()) {
        auto encoded = assets::write_wormhead_rules(scheme.wormhead_rules());
        if (!encoded) {
            return std::unexpected(std::format("{} can't be written: {}", shown_path(name, RULES_EXTENSION),
                                               rules_error_text(encoded.error())));
        }

        rules_file = std::move(*encoded);
    }

    assets::SchemeBody body;
    std::ranges::copy(scheme.bytes(), body.bytes.begin());
    const std::vector<std::uint8_t> file = assets::write_scheme(body);

    const filesystem::GameFolder folder(game_folder);
    const std::string scheme_path = relative_path(name, EXTENSION);
    const bool existed = has_entry(folder.entries(USER_SCHEMES, filesystem::EntryKind::FILES), name, EXTENSION);
    const auto saved = folder.save(scheme_path, file);
    if (!saved) {
        return std::unexpected(write_failure(shown_path(name, EXTENSION), "written", saved.error()));
    }

    if (!rules_file) {
        return remove_rules_file(folder, name);
    }

    const auto saved_rules = folder.save(relative_path(name, RULES_EXTENSION), *rules_file);
    if (!saved_rules) {
        if (!existed) {
            const auto cleaned = folder.remove(scheme_path);
            (void)cleaned;
        }

        return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "written", saved_rules.error()));
    }

    return {};
}

std::expected<void, std::string> delete_user_scheme(const std::filesystem::path& game_folder, std::string_view name) {
    const filesystem::GameFolder folder(game_folder);
    if (const auto removed = folder.remove(relative_path(name, EXTENSION)); !removed) {
        return std::unexpected(write_failure(shown_path(name, EXTENSION), "deleted", removed.error()));
    }

    return remove_rules_file(folder, name);
}

}  // namespace wh::game
