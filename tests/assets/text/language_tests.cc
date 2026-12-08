// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::language: the file's shape, values joined across pieces,
// comments, escapes, conditionals, every error and the line it reports, the
// charset, name-only reads, the key table, lookups with fallbacks, the
// search paths and the consumers.
#include <wh/assets/text/language.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::assets::LanguageError;
using wh::assets::LanguageFile;
using wh::assets::LanguageNote;
using wh::assets::LanguageString;
using wh::assets::LanguageTable;
using wh::assets::LanguageWarning;

namespace {

constexpr std::string_view BOM = "\xEF\xBB\xBF";

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> out;

    for (const char character : text) {
        out.push_back(static_cast<std::uint8_t>(character));
    }

    return out;
}

LanguageFile read(std::string_view text) {
    auto file = wh::assets::read_language_file(bytes(text));
    REQUIRE(file.has_value());
    return std::move(*file);
}

std::vector<std::string> values(const LanguageFile& file) {
    std::vector<std::string> out;
    out.reserve(file.entries.size());

    for (const auto& entry : file.entries) {
        out.emplace_back(file.value(entry));
    }

    return out;
}

std::vector<std::string> keys(const LanguageFile& file) {
    std::vector<std::string> out;
    out.reserve(file.entries.size());

    for (const auto& entry : file.entries) {
        out.push_back(entry.key);
    }

    return out;
}

void check_error(std::string_view text, LanguageError error, std::uint32_t line) {
    const auto file = wh::assets::read_language_file(bytes(text));
    REQUIRE_FALSE(file.has_value());
    CHECK(file.error().error == error);
    CHECK(file.error().line == line);
}

std::string with_bom(std::string_view text) { return std::string(BOM) + std::string(text); }

}  // namespace

TEST_CASE("a file is a name, then keys with quoted pieces joined", "[language]") {
    const LanguageFile file =
        read(with_bom("English\r\n#version 3.8.1\r\nYES \"Yes\" # c\r\nNO\r\n \"a\" \"b\"\r\nOK\r\nZZ \"z\"\r\n"));
    CHECK(file.strings.substr(0, 9) == std::string("\0English\0", 9));
    CHECK(file.name_offset == 1);
    CHECK(file.name() == "English");
    CHECK(keys(file) == std::vector<std::string>{"YES", "NO", "OK", "ZZ"});
    CHECK(values(file) == std::vector<std::string>{"Yes", "ab", "", "z"});
    CHECK(file.entries[2].quoted_pieces == 0);
    CHECK(file.notes == std::vector<LanguageNote>{{LanguageWarning::KEY_WITHOUT_VALUE, 6}});
}

TEST_CASE("quotes and '#' belong to a key when nothing separates them", "[language]") {
    CHECK(keys(read(with_bom("E\nYES\"a\" \"b\"\n"))) == std::vector<std::string>{"YES\"a\""});
    CHECK(keys(read(with_bom("E\nY#S \"#\"\n"))) == std::vector<std::string>{"Y#S"});
    CHECK(values(read(with_bom("E\nYES \"#\"\n"))) == std::vector<std::string>{"#"});
    // A file can end right after a value; a key that starts with a multi-byte
    // character starts at its last byte.
    CHECK(values(read(with_bom("E\nYES \"a\""))) == std::vector<std::string>{"a"});
    CHECK(keys(read(with_bom("E\n\xC3\x89K \"a\"\n"))) == std::vector<std::string>{"\x89K"});
    // isspace is tab to CR and space: a control byte below tab is a key byte.
    CHECK(keys(read(with_bom("E\n\x01K\x08 \"a\"\n"))) == std::vector<std::string>{"\x01K\x08"});
}

TEST_CASE("a NUL in quotes is kept, and the value ends there for its readers", "[language]") {
    const LanguageFile file = read(with_bom(std::string_view("E\nK \"a\0b\"\n", 10)));
    CHECK(values(file) == std::vector<std::string>{"a"});
    CHECK(file.strings.substr(file.entries[0].offset, 4) == std::string("a\0b\0", 4));
    CHECK(file.notes == std::vector<LanguageNote>{{LanguageWarning::NUL_IN_VALUE, 2}});
}

TEST_CASE("the name is one word", "[language]") {
    const LanguageFile file = read(with_bom("Brazilian Portuguese\r\nYES \"Sim\"\r\n"));
    CHECK(file.name() == "Brazilian");
    CHECK(keys(file) == std::vector<std::string>{"Portuguese", "YES"});
    CHECK(file.entries[0].quoted_pieces == 0);
}

TEST_CASE("escapes become WA.exe's control bytes", "[language]") {
    CHECK(values(read(with_bom("E\nK \"\\\"\\\\\\n\\m\\_\\1\\9\\,\\:\\}\\I\"\n"))) ==
          std::vector<std::string>{"\"\\\n\x0B\xA0\x11\x19\x1A\x1D\x1E\x1F"});
    CHECK(values(read(with_bom("E\nK \"\\{<3,a\\}\\{>=1F,b,c\\}\\{+0,d\\}\\{-0,e\\}\"\n"))) ==
          std::vector<std::string>{"\x1B"
                                   "3,a\x1E\x1B"
                                   "1F,\x1D"
                                   "b,c\x1E\x1C"
                                   "0,d\x1E\x1C"
                                   "0,\x1D"
                                   "e\x1E"});
    CHECK(values(read(with_bom("E\nA \"\\{-0\\,,\"\n"))) == std::vector<std::string>{"\x1C"
                                                                                     "0\x1A,\x1D"});
}

TEST_CASE("an armed ELSE lands after the next comma, even in a later value", "[language]") {
    const LanguageFile file = read(with_bom("E\nA \"\\{>=1\"\nB \"x,y\"\n"));
    CHECK(values(file)[1] == "x,\x1Dy");
    CHECK(file.notes == std::vector<LanguageNote>{{LanguageWarning::ELSE_CROSSES_ENTRY, 3}});
}

TEST_CASE("every error and the line WA.exe reports it on", "[language]") {
    check_error("", LanguageError::EMPTY_FILE, 0);
    check_error("English\n", LanguageError::ABSENT_BYTE_ORDER_MARK, 1);
    check_error("\n" + with_bom("E\n"), LanguageError::ABSENT_BYTE_ORDER_MARK, 2);
    check_error(with_bom("E\r\nK \"a\\\r\n\""), LanguageError::UNKNOWN_ESCAPE_SEQUENCE, 2);
    check_error(with_bom("E\nK \"a\nb\"\n"), LanguageError::UNTERMINATED_STRING, 3);  // the LF counts first
    check_error(with_bom("E\r\nK \"a\r\nb\"\r\n"), LanguageError::UNTERMINATED_STRING, 2);
    check_error(with_bom("E\nK \"\\x\"\n"), LanguageError::UNKNOWN_ESCAPE_SEQUENCE, 2);
    check_error(with_bom("E\nK \"\\0\"\n"), LanguageError::UNKNOWN_ESCAPE_SEQUENCE, 2);
    check_error(with_bom("E\nK \"\\{<a\"\n"), LanguageError::UNKNOWN_CHARACTER_IN_CONDITIONAL, 2);
    check_error(with_bom("E\nK \"\\{<<1\"\n"), LanguageError::UNKNOWN_CONDITIONAL, 2);
    check_error(with_bom("E\nK \"\\{1\"\n"), LanguageError::UNKNOWN_CONDITIONAL, 2);
    check_error(with_bom("E\nK \"\\{<\xD0\x90\"\n"), LanguageError::UNKNOWN_CONDITIONAL, 2);  // Cyrillic A
    check_error(with_bom("E\nK \"a"), LanguageError::UNEXPECTED_END_OF_FILE, 2);
    check_error(with_bom("E\nK"), LanguageError::UNEXPECTED_END_OF_FILE, 2);
    check_error(with_bom("E\n# only a comment\n"), LanguageError::UNEXPECTED_END_OF_FILE, 3);
    check_error(with_bom("E"), LanguageError::UNEXPECTED_END_OF_FILE, 1);
    check_error(with_bom("E\nK \"\xC3\"\n"), LanguageError::INVALID_UTF8_SEQUENCE, 2);
    check_error(with_bom("E\nK \"\xC0\x80\"\n"), LanguageError::INVALID_UTF8_SEQUENCE, 2);
    check_error(with_bom("E\n# \xED\xA0\x80\n"), LanguageError::INVALID_UTF8_SEQUENCE, 2);  // in a comment too
    check_error(with_bom("E\nK \"\xF0\x9F\x98\x80\"\n"), LanguageError::UNICODE_CHARACTER_OUT_OF_RANGE, 2);
    check_error(std::string("\xFF\xFE"
                            "E\0",
                            4),
                LanguageError::INVALID_UTF8_SEQUENCE, 1);

    CHECK(wh::assets::language_error_text({LanguageError::UNTERMINATED_STRING, 2}) ==
          "Error on line 2: Unterminated string");
    CHECK(wh::assets::language_error_text({LanguageError::EMPTY_FILE, 0}) == "Empty language file");
}

TEST_CASE("the text of every error", "[language]") {
    // The game's "Error on line %d: %s" with the reasons of section 5.
    const std::vector<std::pair<LanguageError, std::string_view>> reasons{
        {LanguageError::ABSENT_BYTE_ORDER_MARK, "Absent Byte Order Mark"},
        {LanguageError::INVALID_UTF8_SEQUENCE, "Invalid UTF-8 sequence"},
        {LanguageError::UNICODE_CHARACTER_OUT_OF_RANGE, "Unicode character out of range"},
        {LanguageError::UNTERMINATED_STRING, "Unterminated string"},
        {LanguageError::UNKNOWN_ESCAPE_SEQUENCE, "Unknown escape sequence"},
        {LanguageError::UNKNOWN_CHARACTER_IN_CONDITIONAL, "Unknown character in conditional"},
        {LanguageError::UNKNOWN_CONDITIONAL, "Unknown conditional"},
        {LanguageError::UNEXPECTED_END_OF_FILE, "Unexpected end of file"},
    };

    for (const auto& [error, reason] : reasons) {
        CHECK(wh::assets::language_error_text({error, 7}) == "Error on line 7: " + std::string(reason));
    }
}

TEST_CASE("a character cut by the end of the file is dropped", "[language]") {
    const LanguageFile file = read(with_bom("E\nYES \"a\" \xE2\x82"));
    CHECK(values(file) == std::vector<std::string>{"a"});
    CHECK(file.notes.back().warning == LanguageWarning::CUT_SEQUENCE_AT_END);
}

TEST_CASE("characters become WA's internal charset", "[language]") {
    CHECK(wh::assets::to_internal_char('A') == 'A');
    CHECK(wh::assets::to_internal_char(0xA0) == 0xA0);
    CHECK(wh::assets::to_internal_char(0xE9) == 0xE9);
    CHECK(wh::assets::to_internal_char(0xB0) == 0x7F);
    CHECK(wh::assets::to_internal_char(0x410) == 'A');
    CHECK(wh::assets::to_internal_char(0x411) == 0x80);
    CHECK(wh::assets::to_internal_char(0x451) == 0xEB);
    CHECK(wh::assets::to_internal_char(0x401) == 0xCB);
    CHECK(wh::assets::to_internal_char(0x100) == 0x7F);  // below the Turkish and Hungarian letters
    CHECK(wh::assets::to_internal_char(0x11D) == 0x7F);
    CHECK(wh::assets::to_internal_char(0x11E) == 0xB9);
    CHECK(wh::assets::to_internal_char(0x151) == 0xB6);
    CHECK(wh::assets::to_internal_char(0x178) == 0x7F);
    CHECK(wh::assets::to_internal_char(0x2019) == 0x7F);
    const LanguageFile file =
        read(with_bom("Fran\xC3\xA7"
                      "ais\nK \"\xE2\x80\x99\"\n"));
    CHECK(file.name() ==
          "Fran\xE7"
          "ais");
    CHECK(values(file) == std::vector<std::string>{"\x7F"});
    CHECK(file.notes == std::vector<LanguageNote>{{LanguageWarning::UNMAPPED_CHARACTER, 2}});
    // U+007F itself is 0x7F too, but nothing was lost.
    const LanguageFile delete_character = read(with_bom("E\nK \"\x7F\"\n"));
    CHECK(values(delete_character) == std::vector<std::string>{"\x7F"});
    CHECK(delete_character.notes.empty());
}

TEST_CASE("the options list reads only the name", "[language]") {
    CHECK(wh::assets::read_language_name(bytes(with_bom("Deutsch\r\nK \"\\x\""))) == "Deutsch");
    CHECK(wh::assets::read_language_name(bytes(with_bom(std::string(300, 'X') + "\n"))).empty());
    CHECK(wh::assets::read_language_name(bytes("Deutsch\n")).empty());
    CHECK(wh::assets::read_language_name(bytes(with_bom(" \nK \"a\"\n"))).empty());
    CHECK(wh::assets::read_language_name({}).empty());
}

TEST_CASE("keys are WA.exe's 2104 names, matched exactly", "[language]") {
    const auto keys_table = wh::assets::language_keys();
    CHECK(keys_table.size() == 2104);
    CHECK(keys_table[0] == "BLANK");
    CHECK(keys_table[0x783] == "START_SOUND_LOAD_ERROR");
    CHECK(wh::assets::language_key(LanguageString::ERROR_STRING) == "ERROR");
    CHECK(wh::assets::find_language_string("ERROR") == LanguageString::ERROR_STRING);
    CHECK(wh::assets::find_language_string("MISSIONSUCCESS_MESSAGE_2a") == LanguageString::MISSIONSUCCESS_MESSAGE_2A);
    CHECK_FALSE(wh::assets::find_language_string("error").has_value());
    CHECK_FALSE(wh::assets::find_language_string("YES ").has_value());
    CHECK_FALSE(wh::assets::find_language_string("A").has_value());  // sorts before a key it is not
    CHECK_FALSE(wh::assets::find_language_string("").has_value());

    for (std::size_t index = 0; index < keys_table.size(); ++index) {
        CHECK(wh::assets::find_language_string(keys_table[index]) == static_cast<LanguageString>(index));
    }
}

TEST_CASE("a table keeps known keys, the last of repeated ones", "[language]") {
    const LanguageTable table(read(with_bom("E\nYES \"a\"\nYES \"b\"\nNO \nZZZ \"z\"\n")));
    CHECK(table.find(LanguageString::YES) == "b");
    CHECK(table.find(LanguageString::NO) == "");
    CHECK_FALSE(table.find(LanguageString::OK).has_value());
    CHECK(table.unknown_keys() == std::vector<std::string>{"ZZZ"});
    CHECK(table.repeated_keys() == std::vector<LanguageString>{LanguageString::YES});
    // The file stays whole: the earlier YES is still in the buffer.
    CHECK(table.file().entries.size() == 4);
    CHECK(table.file().value(table.file().entries[0]) == "a");
}

TEST_CASE("a string falls back to English, then to its key", "[language]") {
    const LanguageTable english(read(with_bom("English\nYES \"Yes\"\nNO \"No\"\n")));
    const LanguageTable current(read(with_bom("Deutsch\nYES \"Ja\"\nNO\n")));
    CHECK(wh::assets::localized_string(LanguageString::YES, &current, &english) == "Ja");
    CHECK(wh::assets::localized_string(LanguageString::NO, &current, &english).empty());  // hides English
    CHECK(wh::assets::localized_string(LanguageString::CANCEL, &current, &english) == "CANCEL");
    CHECK(wh::assets::localized_string(LanguageString::YES, nullptr, &english) == "Yes");
}

TEST_CASE("the files a language is looked for in", "[language]") {
    CHECK(wh::assets::base_language_path({}) == "DATA\\User\\Languages\\3.8.1\\English.txt");
    const auto french = wh::assets::language_file_candidates("French", {});
    CHECK(french.if_present == std::vector<std::string>{"User\\Languages\\3.8.1\\French.txt"});
    CHECK(french.otherwise == "DATA\\User\\Languages\\3.8.1\\French.txt");
    const auto english = wh::assets::language_file_candidates("English", {});
    CHECK(english.if_present == std::vector<std::string>{"User\\Languages\\3.8.1\\English.txt"});
    CHECK_FALSE(english.otherwise.has_value());
    CHECK(wh::assets::language_file_candidates("english", {}).otherwise.has_value());
    const std::vector<std::string> folders{"a/", "b", "c\\"};
    const auto custom = wh::assets::language_file_candidates("X", folders);
    CHECK(custom.if_present == std::vector<std::string>{"c\\X.txt", "b\\X.txt"});
    CHECK(custom.otherwise == "a/X.txt");
    CHECK(wh::assets::base_language_path(folders) == "a/\\English.txt");
    // An empty folder (/langdir "") gets no separator; English's "%s\\%s"
    // still has one.
    const std::vector<std::string> empty_first{"", "u"};
    const auto relative = wh::assets::language_file_candidates("X", empty_first);
    CHECK(relative.if_present == std::vector<std::string>{"u\\X.txt"});
    CHECK(relative.otherwise == "X.txt");
    CHECK(wh::assets::base_language_path(empty_first) == "\\English.txt");
}

TEST_CASE("conditionals keep the text whose condition holds", "[language]") {
    const std::string_view versioned =
        "x\x1B"
        "3,a\x1E\x1B"
        "3,\x1D"
        "b\x1Ey";
    CHECK(wh::assets::apply_conditionals(versioned, 2, false) == "xay");
    CHECK(wh::assets::apply_conditionals(versioned, 3, false) == "xby");
    CHECK(wh::assets::apply_conditionals("x\x1C"
                                         "0,a\x1E\x1C"
                                         "0,\x1D"
                                         "b\x1E",
                                         0, true) == "xa");
    CHECK(wh::assets::apply_conditionals("x\x1C"
                                         "0,a\x1E\x1C"
                                         "0,\x1D"
                                         "b\x1E",
                                         0, false) == "xb");
    CHECK(wh::assets::apply_conditionals("a\x1E"
                                         "b",
                                         0, false) == "a}b");
    CHECK(wh::assets::apply_conditionals("a\x1D"
                                         "b",
                                         0, false) == "a");
    CHECK(wh::assets::apply_conditionals("a\x1B"
                                         "0,b",
                                         0, false) == "a<0");  // invalid: the comma became NUL
    CHECK(wh::assets::apply_conditionals("a\x1B"
                                         "b",
                                         0, false) == "a<b");    // no comma
}

TEST_CASE("a condition's number is strtol(text, 16) up to the comma", "[language]") {
    const auto version_below = [](std::string_view number, std::int32_t engine_version) {
        return wh::assets::apply_conditionals("\x1B" + std::string(number) + ",a", engine_version, false);
    };
    // Leading white space, a sign, a 0x prefix, either case, and anything after the digits.
    CHECK(version_below(" \t3", 2) == "a");
    CHECK(version_below("+3", 2) == "a");
    CHECK(version_below("0x1f", 30) == "a");
    CHECK(version_below("0x1f", 31).empty());
    CHECK(version_below("0X1F", 30) == "a");
    CHECK(version_below("3 ", 2) == "a");
    CHECK(version_below("3g", 2) == "a");
    CHECK(version_below("3:", 2) == "a");
    CHECK(version_below("3G", 2) == "a");
    // N must be 1..0x7FFFFFFE: the rest prints '<' and the text up to the comma.
    CHECK(version_below(" ", 2) == "< ");
    CHECK(version_below("-3", -5) == "<-3");
    CHECK(version_below("7FFFFFFF", 2) == "<7FFFFFFF");
    CHECK(version_below("FFFFFFFFFFFF", 2) == "<FFFFFFFFFFFF");  // strtol saturates
    CHECK(version_below("7FFFFFFE", 2) == "a");

    // IF_COMPATIBLE: N = 0 follows the flag, N >= 1 is false, the rest prints '+'.
    const auto compatible = [](std::string_view number) {
        return wh::assets::apply_conditionals("\x1C" + std::string(number) + ",a\x1E" + "b", 0, true);
    };
    CHECK(compatible("0") == "ab");
    CHECK(compatible("1") == "b");
    CHECK(compatible("-1") == "+-1");
    CHECK(compatible("80000000") == "+80000000");

    // strchr stops at a NUL: a comma after one is not seen.
    CHECK(wh::assets::apply_conditionals(std::string_view("\x1B"
                                                          "3\0,a",
                                                          5),
                                         2, false) == "<3");
}

TEST_CASE("lists split on the item separator", "[language]") {
    CHECK(wh::assets::split_items("a\x1A"
                                  "b\x1A\x1A") == std::vector<std::string_view>{"a", "b"});
    CHECK(wh::assets::split_items("a\x1A\x1A"
                                  "b") == std::vector<std::string_view>{"a", "", "b"});
    CHECK(wh::assets::split_items("") == std::vector<std::string_view>{""});
}

TEST_CASE("arguments and the grammar suffix fill a template", "[language]") {
    const LanguageTable english(read(with_bom("English\nVOWELS \"aeiou\"\nCONSONANTS \"bcd\"\n")));
    const auto grammar = wh::assets::grammar_sets(nullptr, &english);
    CHECK(grammar.vowels.test('a'));
    CHECK(grammar.consonants.test('d'));
    const std::vector<std::string_view> one{"A"};
    CHECK(wh::assets::fill_arguments("\x11 and \x12 \x19", one, grammar) == "A and ? \x19");
    const std::vector<std::string_view> box{"Box"};
    const std::vector<std::string_view> bod{"Bod"};
    const std::vector<std::string_view> boa{"Boa"};
    CHECK(wh::assets::fill_arguments("\x11\x1F", box, grammar) == "Box:");
    CHECK(wh::assets::fill_arguments("\x11\x1F", bod, grammar) == "Bodi");
    CHECK(wh::assets::fill_arguments("\x11\x1F", boa, grammar) == "Boa");
    CHECK(wh::assets::fill_arguments("\x1F", one, grammar) == ":");
    // Without the two strings their key names stand in.
    const auto fallback = wh::assets::grammar_sets(nullptr, nullptr);
    CHECK(fallback.vowels.test('V'));
    CHECK(fallback.consonants.test('C'));
}
