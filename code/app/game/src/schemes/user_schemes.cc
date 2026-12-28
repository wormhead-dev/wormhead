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

// The scheme `name` as WA reads it when it is picked, with the rules of the
// .wscx file beside it when there is one.
std::expected<MatchScheme, std::string> read_scheme_file(const filesystem::GameFolder& folder, std::string_view name) {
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
    if (const auto rules_bytes = folder.read(relative_path(name, RULES_EXTENSION))) {
        const auto read_rules = assets::read_wormhead_rules(*rules_bytes);
        if (!read_rules) {
            return std::unexpected(std::format("{} can't be read: {}", shown_path(name, RULES_EXTENSION),
                                               rules_error_text(read_rules.error())));
        }

        rules = *read_rules;
    }

    return MatchScheme::from_file(std::string(name), read->body.bytes, rules);
}

// The scheme `name`'s .wscx file taken away, once the scheme's own file is
// written or gone. A scheme that has none is as it should be.
std::expected<void, SchemeFileError> remove_rules_file(const filesystem::GameFolder& folder, std::string_view name) {
    const auto removed = folder.remove(relative_path(name, RULES_EXTENSION));
    if (!removed && removed.error() != std::errc::no_such_file_or_directory) {
        return std::unexpected(SchemeFileError{
            .reason = write_failure(shown_path(name, RULES_EXTENSION), "deleted", removed.error()),
            .rules_only = true,
        });
    }

    return {};
}

}  // namespace

std::vector<UserScheme> read_user_schemes(const std::filesystem::path& game_folder) {
    const filesystem::GameFolder folder(game_folder);
    std::vector<UserScheme> schemes;
    for (const std::string& entry : folder.entries(USER_SCHEMES, filesystem::EntryKind::FILES)) {
        if (!ids::ends_with_ignoring_case(entry, EXTENSION) || !listed_name(entry) || builtin_export(entry)) {
            continue;
        }

        std::string name = entry.substr(0, entry.size() - EXTENSION.size());
        auto scheme = read_scheme_file(folder, name);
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

std::expected<void, SchemeFileError> save_user_scheme(const std::filesystem::path& game_folder, std::string_view name,
                                                      const MatchScheme& scheme) {
    std::optional<std::vector<std::uint8_t>> rules_file;
    if (scheme.has_wormhead_rules()) {
        auto encoded = assets::write_wormhead_rules(scheme.wormhead_rules());
        if (!encoded) {
            return std::unexpected(SchemeFileError{
                .reason = std::format("{} can't be written: {}", shown_path(name, RULES_EXTENSION),
                                      rules_error_text(encoded.error())),
                .rules_only = false,
            });
        }

        rules_file = std::move(*encoded);
    }

    assets::SchemeBody body;
    std::ranges::copy(scheme.bytes(), body.bytes.begin());
    const std::vector<std::uint8_t> file = assets::write_scheme(body);

    // Each file is replaced whole or left as it was. The scheme goes first:
    // where its rules then can't be written, the file of rules it had stays
    // and the player is told that the scheme is saved without them.
    const filesystem::GameFolder folder(game_folder);
    if (const auto saved = folder.save(relative_path(name, EXTENSION), file); !saved) {
        return std::unexpected(SchemeFileError{
            .reason = write_failure(shown_path(name, EXTENSION), "written", saved.error()),
            .rules_only = false,
        });
    }

    if (!rules_file) {
        return remove_rules_file(folder, name);
    }

    if (const auto saved = folder.save(relative_path(name, RULES_EXTENSION), *rules_file); !saved) {
        return std::unexpected(SchemeFileError{
            .reason = write_failure(shown_path(name, RULES_EXTENSION), "written", saved.error()),
            .rules_only = true,
        });
    }

    return {};
}

std::expected<void, SchemeFileError> delete_user_scheme(const std::filesystem::path& game_folder,
                                                        std::string_view name) {
    const filesystem::GameFolder folder(game_folder);
    if (const auto removed = folder.remove(relative_path(name, EXTENSION)); !removed) {
        return std::unexpected(SchemeFileError{
            .reason = write_failure(shown_path(name, EXTENSION), "deleted", removed.error()),
            .rules_only = false,
        });
    }

    return remove_rules_file(folder, name);
}

}  // namespace wh::game
