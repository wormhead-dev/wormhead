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
// oversized .wscx file is rejected without reading it whole.
constexpr std::size_t MOST_RULES_BYTES = 4096;
// Well above a valid WA scheme file (407 bytes), bounding the snapshot taken
// to restore an overwritten .wsc if writing or removing its sidecar fails.
constexpr std::size_t MOST_SCHEME_BYTES = 4096;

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

std::vector<std::string> matching_named_files(const filesystem::GameFolder& folder, std::string_view name,
                                              std::string_view extension) {
    return folder.matching_entries(USER_SCHEMES, std::format("{}{}", name, extension));
}

std::string entry_path(std::string_view entry) { return std::format("{}\\{}", USER_SCHEMES, entry); }

std::string ambiguous_files_error(std::string_view name, std::string_view extension,
                                  std::span<const std::string> matches) {
    std::string listed;
    for (const std::string& match : matches) {
        if (!listed.empty()) {
            listed += ", ";
        }

        listed += filesystem::utf8_file_name(match).value_or(match);
    }

    return std::format("{} has more than one matching file: {}", shown_path(name, extension), listed);
}

std::string aliased_files_error(std::string_view name) {
    return std::format("{} and {} refer to the same file", shown_path(name, EXTENSION),
                       shown_path(name, RULES_EXTENSION));
}

std::string aliased_staging_error(std::string_view name) {
    return std::format("{} staging file refers to an existing scheme or rules file", shown_path(name, EXTENSION));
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
                                                                  std::string_view name, std::string_view rules_path) {
    const auto bytes = folder.read_bounded(rules_path, MOST_RULES_BYTES);
    if (!bytes) {
        if (bytes.error() == filesystem::ReadError::TOO_LARGE) {
            return std::unexpected(std::format("{} can't be read: it is too large", shown_path(name, RULES_EXTENSION)));
        }

        return std::unexpected(std::format("{} can't be read", shown_path(name, RULES_EXTENSION)));
    }

    const auto rules = assets::read_wormhead_rules(*bytes);
    if (!rules) {
        return std::unexpected(
            std::format("{} can't be read: {}", shown_path(name, RULES_EXTENSION), rules_error_text(rules.error())));
    }

    return *rules;
}

std::expected<std::string, std::string> move_rules_backup(const filesystem::GameFolder& folder, std::string_view name,
                                                          std::string_view rules_path) {
    // Keep the backup name short and bounded (independent of the scheme name's
    // length), retrying atomically only when a slot is already taken.
    for (std::size_t attempt = 0;; ++attempt) {
        std::string backup = entry_path(std::format(".wh-del-{}.tmp", attempt));
        const auto moved = folder.move_exact_entry(rules_path, backup, filesystem::MoveTarget::PRIVATE);
        if (moved) {
            return backup;
        }

        if (moved.error() != std::errc::file_exists) {
            return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "deleted", moved.error()));
        }
    }
}

std::expected<MatchScheme, std::string> read_scheme_file(const filesystem::GameFolder& folder, std::string_view name,
                                                         std::span<const std::string> rules_matches) {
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
    if (rules_matches.size() > 1) {
        return std::unexpected(ambiguous_files_error(name, RULES_EXTENSION, rules_matches));
    }

    if (rules_matches.size() == 1) {
        const std::string rules_path = entry_path(rules_matches.front());
        if (folder.same_file(relative_path(name, EXTENSION), rules_path)) {
            return std::unexpected(aliased_files_error(name));
        }

        const auto read_rules = read_rules_file(folder, name, rules_path);
        if (!read_rules) {
            return std::unexpected(read_rules.error());
        }

        rules = *read_rules;
    }

    return MatchScheme::from_file(std::string(name), read->body.bytes, rules);
}

std::expected<void, std::string> remove_rules_file(const filesystem::GameFolder& folder, std::string_view name,
                                                   std::string_view rules_path) {
    const auto removed = folder.remove(rules_path);
    if (!removed && removed.error() != std::errc::no_such_file_or_directory) {
        return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "deleted", removed.error()));
    }

    return {};
}

std::string rollback_scheme(const filesystem::GameFolder& folder, std::string_view name,
                            const std::optional<std::vector<std::uint8_t>>& previous_scheme,
                            std::string_view primary_error) {
    const std::string scheme_path = relative_path(name, EXTENSION);
    const std::string scheme_shown = shown_path(name, EXTENSION);
    if (!previous_scheme) {
        if (const auto cleaned = folder.remove(scheme_path); !cleaned) {
            return std::format("{}; restoring {} also failed: {}", primary_error, scheme_shown,
                               write_failure(scheme_shown, "deleted", cleaned.error()));
        }

        return std::string(primary_error);
    }

    if (const auto restored = folder.save(scheme_path, *previous_scheme); !restored) {
        return std::format("{}; restoring {} also failed: {}", primary_error, scheme_shown,
                           write_failure(scheme_shown, "written", restored.error()));
    }

    return std::string(primary_error);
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
        auto scheme = read_scheme_file(folder, name, matching_named_files(folder, name, RULES_EXTENSION));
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
    const std::vector<std::string> scheme_matches = matching_named_files(folder, name, EXTENSION);
    if (scheme_matches.size() > 1) {
        return std::unexpected(ambiguous_files_error(name, EXTENSION, scheme_matches));
    }

    const std::vector<std::string> rules_matches = matching_named_files(folder, name, RULES_EXTENSION);
    if (rules_matches.size() > 1) {
        return std::unexpected(ambiguous_files_error(name, RULES_EXTENSION, rules_matches));
    }

    const std::string scheme_path =
        scheme_matches.size() == 1 ? entry_path(scheme_matches.front()) : relative_path(name, EXTENSION);
    const std::string rules_path =
        rules_matches.size() == 1 ? entry_path(rules_matches.front()) : relative_path(name, RULES_EXTENSION);
    if (folder.same_file(scheme_path, rules_path)) {
        return std::unexpected(aliased_files_error(name));
    }

    if (folder.staging_aliases(scheme_path, scheme_path) || folder.staging_aliases(scheme_path, rules_path) ||
        folder.staging_aliases(rules_path, scheme_path) || folder.staging_aliases(rules_path, rules_path)) {
        return std::unexpected(aliased_staging_error(name));
    }

    const bool existed = scheme_matches.size() == 1;
    std::optional<std::vector<std::uint8_t>> previous_scheme;
    if (existed) {
        auto snapshot = folder.read_bounded(scheme_path, MOST_SCHEME_BYTES);
        if (!snapshot) {
            const std::string_view reason = snapshot.error() == filesystem::ReadError::TOO_LARGE
                                                ? "is too large to back up"
                                                : "can't be read to back up";
            return std::unexpected(
                std::format("{} can't be replaced: the existing file {}", shown_path(name, EXTENSION), reason));
        }

        previous_scheme = std::move(*snapshot);
    }

    const auto saved = folder.save(scheme_path, file);
    if (!saved) {
        return std::unexpected(write_failure(shown_path(name, EXTENSION), "written", saved.error()));
    }

    // Catches a pre-existing symlink sidecar that pointed to the new .wsc path.
    if (!existed && folder.same_file(scheme_path, rules_path)) {
        return std::unexpected(rollback_scheme(folder, name, previous_scheme, aliased_files_error(name)));
    }

    if (!rules_file) {
        if (const auto removed = remove_rules_file(folder, name, rules_path); !removed) {
            return std::unexpected(rollback_scheme(folder, name, previous_scheme, removed.error()));
        }

        return {};
    }

    const auto saved_rules = folder.save(rules_path, *rules_file);
    if (!saved_rules) {
        return std::unexpected(
            rollback_scheme(folder, name, previous_scheme,
                            write_failure(shown_path(name, RULES_EXTENSION), "written", saved_rules.error())));
    }

    return {};
}

std::expected<void, std::string> delete_user_scheme(const std::filesystem::path& game_folder, std::string_view name) {
    const filesystem::GameFolder folder(game_folder);
    const std::vector<std::string> scheme_matches = matching_named_files(folder, name, EXTENSION);
    if (scheme_matches.size() > 1) {
        return std::unexpected(ambiguous_files_error(name, EXTENSION, scheme_matches));
    }

    const std::string scheme_path =
        scheme_matches.size() == 1 ? entry_path(scheme_matches.front()) : relative_path(name, EXTENSION);
    if (scheme_matches.empty() || folder.is_directory_entry(scheme_path)) {
        if (const auto removed = folder.remove(scheme_path); !removed) {
            return std::unexpected(write_failure(shown_path(name, EXTENSION), "deleted", removed.error()));
        }

        return {};
    }

    const std::vector<std::string> rules_matches = matching_named_files(folder, name, RULES_EXTENSION);
    if (rules_matches.size() > 1) {
        return std::unexpected(ambiguous_files_error(name, RULES_EXTENSION, rules_matches));
    }

    const std::string rules_path =
        rules_matches.size() == 1 ? entry_path(rules_matches.front()) : relative_path(name, RULES_EXTENSION);
    if (folder.same_file(scheme_path, rules_path)) {
        return std::unexpected(aliased_files_error(name));
    }

    // Move the sidecar aside before removing .wsc so a failure restores the
    // original entry (preserving symlinks and ignoring .wscx.new) intact.
    std::optional<std::string> backup_path;
    if (rules_matches.size() == 1) {
        if (folder.is_directory_entry(rules_path)) {
            return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "deleted",
                                                 std::make_error_code(std::errc::is_a_directory)));
        }

        auto moved = move_rules_backup(folder, name, rules_path);
        if (!moved) {
            return std::unexpected(moved.error());
        }

        backup_path = std::move(*moved);
    }

    if (const auto removed = folder.remove_exact_entry(scheme_path); !removed) {
        const std::string primary = write_failure(shown_path(name, EXTENSION), "deleted", removed.error());
        if (backup_path) {
            if (const auto restored = folder.move_exact_entry(*backup_path, rules_path); !restored) {
                const std::string rules_shown = shown_path(name, RULES_EXTENSION);
                return std::unexpected(std::format("{}; restoring {} also failed: {}", primary, rules_shown,
                                                   write_failure(rules_shown, "written", restored.error())));
            }
        }

        return std::unexpected(primary);
    }

    if (backup_path) {
        if (const auto removed_backup = folder.remove_exact_entry(*backup_path); !removed_backup) {
            return std::unexpected(write_failure(shown_path(name, RULES_EXTENSION), "deleted", removed_backup.error()));
        }
    }

    return {};
}

}  // namespace wh::game
