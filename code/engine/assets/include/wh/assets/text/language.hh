// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::language -- WA.exe 3.8.1's language files
// (DATA\User\Languages\3.8.1\*.txt), as the game reads them, the string
// tables built from them, and what the game does with a string before
// showing it (conditionals, lists, arguments).
//
// A file is strict UTF-8 starting with a byte order mark, then the
// language's name (one word), then keys, each followed by zero or more
// "quoted" pieces that are joined. There are no lines: space, tab, CR and
// LF separate; '#' starts a comment where a key or value could start. Each
// character becomes one byte of WA's internal charset (the HUD fonts'), 0x7F
// for the ones it has none for; escapes become control bytes
// (LanguageCode). Keys are matched exactly against WA.exe's 2104 names.
//
// Strings stay in the internal charset. No file I/O here: the caller reads
// the files (language_file_candidates says which, in which order).
#pragma once

#include <wh/assets/text/language_ids.hh>

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

inline constexpr std::size_t LANGUAGE_STRING_COUNT = 0x838;
inline constexpr std::size_t LANGUAGE_NAME_READ_LIMIT = 0x100;  // what the options list reads of a file
inline constexpr std::string_view LANGUAGE_DATA_FOLDER = R"(DATA\User\Languages\3.8.1)";
inline constexpr std::string_view LANGUAGE_USER_FOLDER = R"(User\Languages\3.8.1)";
inline constexpr std::string_view BASE_LANGUAGE = "English";
inline constexpr std::string_view TEMPLATE_LANGUAGE_FILE = "New.txt";  // never listed

// Every key, as WA.exe spells it, by id.
[[nodiscard]] std::span<const std::string_view, LANGUAGE_STRING_COUNT> language_keys();
[[nodiscard]] std::string_view language_key(LanguageString id);
// The id of a key: exact and case-sensitive, as the table's hash map matches.
[[nodiscard]] std::optional<LanguageString> find_language_string(std::string_view key);

// The bytes escapes and unmapped characters become.
enum class LanguageCode : std::uint8_t {
    LINE_BREAK = 0x0A,        // \n
    SOFT_BREAK = 0x0B,        // \m (its display is not traced)
    ARGUMENT_1 = 0x11,        // \1 .. \9 are 0x11 .. 0x19; only 1-8 are ever filled
    ARGUMENT_9 = 0x19,
    ITEM_SEPARATOR = 0x1A,    // \,
    IF_VERSION_BELOW = 0x1B,  // \{<N  (\{>=N adds ELSE after the next literal ',')
    IF_COMPATIBLE = 0x1C,     // \{+N  (\{-N adds ELSE likewise)
    ELSE = 0x1D,              // \:
    END_IF = 0x1E,            // \}
    GRAMMAR_SUFFIX = 0x1F,    // \I
    UNMAPPED = 0x7F,          // a character WA.exe has no byte for
    NO_BREAK_SPACE = 0xA0,    // \_
};

// A Unicode character in the internal charset: ASCII and most of Latin-1 as
// they are, Cyrillic through the code-page-1251 table (letters that look
// Latin become Latin), the Turkish and Hungarian letters to 0xB5-0xBE, the
// rest 0x7F.
[[nodiscard]] std::uint8_t to_internal_char(std::uint16_t code_point);

enum class LanguageError : std::uint8_t {
    EMPTY_FILE,
    ABSENT_BYTE_ORDER_MARK,
    INVALID_UTF8_SEQUENCE,  // overlong, surrogate, past U+10FFFF or broken (comments included)
    UNICODE_CHARACTER_OUT_OF_RANGE,  // past U+FFFF
    UNTERMINATED_STRING,             // CR or LF inside quotes
    UNKNOWN_ESCAPE_SEQUENCE,
    UNKNOWN_CHARACTER_IN_CONDITIONAL,
    UNKNOWN_CONDITIONAL,
    UNEXPECTED_END_OF_FILE,  // the data ends anywhere but after a key or its value
};

struct LanguageFailure {
    LanguageError error = LanguageError::EMPTY_FILE;
    std::uint32_t line = 0;  // WA.exe's count: LFs decoded so far + 1; 0 for EMPTY_FILE
};

// The text WA.exe puts in its message box: "Error on line N: ...", or the
// bare reason for EMPTY_FILE.
[[nodiscard]] std::string language_error_text(const LanguageFailure& failure);

// What WA.exe accepts but a tool may want to point out.
enum class LanguageWarning : std::uint8_t {
    KEY_WITHOUT_VALUE,    // gets "", which hides the English string
    UNMAPPED_CHARACTER,   // became 0x7F
    NUL_IN_VALUE,         // the consumers stop at it
    ELSE_CROSSES_ENTRY,   // an ELSE armed by \{>= or \{- landed in a later key's value
    CUT_SEQUENCE_AT_END,  // a multi-byte character cut by the end of the data (dropped)
};

struct LanguageNote {
    LanguageWarning warning = LanguageWarning::KEY_WITHOUT_VALUE;
    std::uint32_t line = 0;

    friend bool operator==(const LanguageNote&, const LanguageNote&) = default;
};

struct LanguageEntry {
    std::string key;           // the file's bytes up to the first NUL (not converted)
    std::uint32_t offset = 0;  // into LanguageFile::strings; never 0
    std::uint32_t line = 0;
    std::uint32_t quoted_pieces = 0;
};

struct LanguageFile {
    // The file's strings: a NUL (offset 0 means "absent"), the name, then
    // every value, each NUL-terminated (internal-charset bytes).
    std::string strings;
    std::uint32_t name_offset = 1;
    std::vector<LanguageEntry> entries;  // every key in file order, unknown and repeated ones too
    std::vector<LanguageNote> notes;

    [[nodiscard]] std::string_view name() const;
    [[nodiscard]] std::string_view value(const LanguageEntry& entry) const;  // up to its first NUL
};

// The whole file read.
[[nodiscard]] std::expected<LanguageFile, LanguageFailure> read_language_file(std::span<const std::uint8_t> file);

// The name from the first 256 bytes; any failure, or no name, gives "" (the
// options list leaves the file out).
[[nodiscard]] std::string read_language_name(std::span<const std::uint8_t> file);

// The strings of one file by id (the 0x0C-byte table object): unknown keys
// are ignored and the last of repeated keys wins.
class LanguageTable {
public:
    explicit LanguageTable(LanguageFile file);

    [[nodiscard]] std::optional<std::string_view> find(LanguageString id) const;

    [[nodiscard]] const LanguageFile& file() const { return file_; }

    [[nodiscard]] const std::vector<std::string>& unknown_keys() const { return unknown_keys_; }

    [[nodiscard]] const std::vector<LanguageString>& repeated_keys() const { return repeated_keys_; }

private:
    LanguageFile file_;
    std::array<std::uint32_t, LANGUAGE_STRING_COUNT> offsets_{};
    std::vector<std::string> unknown_keys_;
    std::vector<LanguageString> repeated_keys_;
};

// A string by id: the current language's string, else English's, else
// the key itself. An empty string counts as present.
[[nodiscard]] std::string_view localized_string(LanguageString id, const LanguageTable* current,
                                                const LanguageTable* english);

// The base language: always from the first search folder ("%s\%s").
[[nodiscard]] std::string base_language_path(std::span<const std::string> search_folders);

// Which files a language loads, without the I/O: the folders from last to
// first; every path but the last is used only if it opens, the last (the
// first folder) whatever happens. Nothing there for "English" (exact case):
// the base table is used again.
struct LanguageCandidates {
    std::vector<std::string> if_present;
    std::optional<std::string> otherwise;
};

[[nodiscard]] LanguageCandidates language_file_candidates(std::string_view stem,
                                                          std::span<const std::string> search_folders);

// ---- what the game does with a string

// Keeps the text whose conditions hold. IF_VERSION_BELOW N holds while
// engine_version < N; IF_COMPATIBLE N holds for N = 0 while the
// compatibility flag is set; ELSE flips the innermost condition, END_IF
// closes it (a stray one prints '}'); a condition without a valid number
// prints '<' or '+' and the text stops at its comma.
[[nodiscard]] std::string apply_conditionals(std::string_view value, std::int32_t engine_version,
                                             bool compatibility_flag);

// Split on ITEM_SEPARATOR after dropping trailing ones; empty items are
// kept.
[[nodiscard]] std::vector<std::string_view> split_items(std::string_view value);

// The bytes after which the grammar suffix is nothing (VOWELS, string 38) or
// 'i' (CONSONANTS, 39); anything else gets ':'. WA.exe takes them from the
// current language, else English, else the key names themselves.
struct GrammarSets {
    std::bitset<256> vowels;
    std::bitset<256> consonants;
};

[[nodiscard]] GrammarSets grammar_sets(const LanguageTable* current, const LanguageTable* english);

// A template with text arguments: ARGUMENT_1-8 take argument n, '?' past
// the last one; ARGUMENT_9 is copied; GRAMMAR_SUFFIX follows the byte
// before it (':' at the start).
[[nodiscard]] std::string fill_arguments(std::string_view value, std::span<const std::string_view> arguments,
                                         const GrammarSets& grammar);

}  // namespace wh::assets
