// SPDX-License-Identifier: GPL-3.0-or-later
// Language files: the reader (its UTF-8 decoder and its state machine), the
// internal charset, the string tables, the English base and the loading by
// name, the conditionals, the lists, the grammar suffix and the templates.
#include <wh/assets/text/language.hh>

#include <text/language_data.hh>

#include <algorithm>
#include <functional>
#include <iterator>
#include <limits>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::uint8_t DECODER_ACCEPT = 0;
constexpr std::uint8_t DECODER_REJECT = 1;
constexpr std::size_t UTF8_CLASS_COUNT = 16;
constexpr std::uint32_t BYTE_ORDER_MARK_CODE_POINT = 0xFEFF;
constexpr std::uint32_t LARGEST_CODE_POINT = 0xFFFF;
constexpr std::uint8_t LINE_FEED = 0x0A;
constexpr std::uint8_t CARRIAGE_RETURN = 0x0D;
constexpr std::uint8_t COMMENT = '#';
constexpr std::uint8_t QUOTE = '"';
constexpr std::uint8_t BACKSLASH = '\\';
constexpr std::uint8_t COMMA = ',';
// The internal charset's ranges.
constexpr std::uint16_t ASCII_END = 0x80;
constexpr std::uint16_t LATIN1_END = 0x100;
constexpr std::uint16_t LATIN1_KEPT_FROM = 0xBF;
constexpr std::array<std::uint16_t, 3> LATIN1_KEPT{0xA0, 0xA1, 0xA3};
constexpr std::uint16_t SPECIAL_FIRST = 0x11E;
constexpr std::uint16_t SPECIAL_LAST = 0x171;
constexpr std::uint16_t CYRILLIC_FIRST = 0x410;
constexpr std::uint16_t CYRILLIC_LAST = 0x44F;
constexpr std::uint16_t CAPITAL_YO = 0x401;
constexpr std::uint16_t SMALL_YO = 0x451;
constexpr std::uint8_t CAPITAL_E_DIAERESIS = 0xCB;
constexpr std::uint8_t SMALL_E_DIAERESIS = 0xEB;
// A template fills only 0x11..0x18.
constexpr std::size_t FILLED_ARGUMENTS = 8;
constexpr char GRAMMAR_AFTER_CONSONANT = 'i';
constexpr char GRAMMAR_OTHERWISE = ':';
constexpr char MISSING_ARGUMENT = '?';
constexpr int HEX_BASE = 16;

enum class State : std::uint8_t {
    BYTE_ORDER_MARK,
    LANGUAGE_NAME,
    BETWEEN_ENTRIES,
    KEY,
    AFTER_KEY,
    QUOTED,
    ESCAPE,
    CONDITIONAL,
};

// A space as the game counts one: tab to CR, and space (isspace in the "C" locale).
bool is_space(std::uint8_t character) { return character == ' ' || (character >= '\t' && character <= '\r'); }

std::uint8_t code(LanguageCode value) { return std::to_underlying(value); }

std::string_view c_string(const std::string& strings, std::size_t offset) {
    const std::size_t end = strings.find('\0', offset);
    return std::string_view(strings).substr(offset, end - offset);
}

std::string_view error_reason(LanguageError error) {
    switch (error) {
    case LanguageError::EMPTY_FILE:
        return "Empty language file";
    case LanguageError::ABSENT_BYTE_ORDER_MARK:
        return "Absent Byte Order Mark";
    case LanguageError::INVALID_UTF8_SEQUENCE:
        return "Invalid UTF-8 sequence";
    case LanguageError::UNICODE_CHARACTER_OUT_OF_RANGE:
        return "Unicode character out of range";
    case LanguageError::UNTERMINATED_STRING:
        return "Unterminated string";
    case LanguageError::UNKNOWN_ESCAPE_SEQUENCE:
        return "Unknown escape sequence";
    case LanguageError::UNKNOWN_CHARACTER_IN_CONDITIONAL:
        return "Unknown character in conditional";
    case LanguageError::UNKNOWN_CONDITIONAL:
        return "Unknown conditional";
    default:  // LanguageError::UNEXPECTED_END_OF_FILE
        return "Unexpected end of file";
    }
}

// The reader over the file's bytes.
class Parser {
public:
    Parser(std::span<const std::uint8_t> file, bool name_only)
        : buffer_(file.begin(), file.end())
        , name_only_(name_only) {
        out_.strings.push_back('\0');  // offset 0 is "absent"
    }

    std::expected<LanguageFile, LanguageFailure> run() {
        for (position_ = 0; position_ < buffer_.size(); ++position_) {
            const std::uint8_t byte = buffer_[position_];
            const std::uint8_t byte_class = language_data::utf8_classes()[byte];
            code_point_ =
                decoder_ != DECODER_ACCEPT ? (code_point_ << 6) | (byte & 0x3Fu) : byte & (0xFFu >> byte_class);
            decoder_ = language_data::utf8_transitions()[UTF8_CLASS_COUNT * decoder_ + byte_class];

            if (decoder_ == DECODER_REJECT) {
                return fail(LanguageError::INVALID_UTF8_SEQUENCE);
            }

            if (decoder_ != DECODER_ACCEPT) {
                continue;
            }

            if (code_point_ > LARGEST_CODE_POINT) {
                return fail(LanguageError::UNICODE_CHARACTER_OUT_OF_RANGE);
            }

            character_ = to_internal_char(static_cast<std::uint16_t>(code_point_));

            if (character_ == LINE_FEED) {
                ++line_;
                in_comment_ = false;
            } else if (in_comment_) {
                continue;
            }

            const auto stopped = step();
            if (!stopped) {
                return std::unexpected(stopped.error());
            }

            if (*stopped) {
                return std::move(out_);  // name-only: done after the name
            }
        }

        if (decoder_ != DECODER_ACCEPT) {
            note(LanguageWarning::CUT_SEQUENCE_AT_END);
        }

        if (state_ != State::AFTER_KEY) {
            return fail(LanguageError::UNEXPECTED_END_OF_FILE);
        }

        register_key();
        return std::move(out_);
    }

private:
    [[nodiscard]] std::unexpected<LanguageFailure> fail(LanguageError error) const {
        return std::unexpected(LanguageFailure{error, line_});
    }

    void note(LanguageWarning warning) { out_.notes.push_back(LanguageNote{warning, line_}); }

    void append(std::uint8_t character) { out_.strings.push_back(static_cast<char>(character)); }

    // A name or value character, as the source gave it.
    void append_text() {
        append(character_);

        if (character_ == code(LanguageCode::UNMAPPED) && code_point_ != code(LanguageCode::UNMAPPED)) {
            note(LanguageWarning::UNMAPPED_CHARACTER);
        }
    }

    std::uint32_t finish() {
        const std::uint32_t offset = mark_;
        out_.strings.push_back('\0');
        mark_ = static_cast<std::uint32_t>(out_.strings.size());
        return offset;
    }

    void register_key() {
        const auto start = buffer_.begin() + static_cast<std::ptrdiff_t>(key_start_);
        const auto end = std::find(start, buffer_.end(), std::uint8_t{0});
        LanguageEntry entry;
        std::transform(start, end, std::back_inserter(entry.key),
                       [](std::uint8_t byte) { return static_cast<char>(byte); });
        entry.offset = finish();
        entry.line = key_line_;
        entry.quoted_pieces = quoted_pieces_;

        if (quoted_pieces_ == 0) {
            out_.notes.push_back(LanguageNote{LanguageWarning::KEY_WITHOUT_VALUE, key_line_});
        }

        out_.entries.push_back(std::move(entry));
    }

    void start_key() {
        key_start_ = position_;  // the last byte of the character
        key_line_ = line_;
        quoted_pieces_ = 0;
        state_ = State::KEY;
    }

    // One character through the reader's state machine; true when a
    // name-only read is done.
    std::expected<bool, LanguageFailure> step() {
        switch (state_) {
        case State::BYTE_ORDER_MARK:
            if (code_point_ != BYTE_ORDER_MARK_CODE_POINT) {
                return fail(LanguageError::ABSENT_BYTE_ORDER_MARK);
            }

            state_ = State::LANGUAGE_NAME;
            return false;
        case State::LANGUAGE_NAME:
            if (!is_space(character_)) {
                append_text();
                return false;
            }

            out_.name_offset = finish();
            state_ = State::BETWEEN_ENTRIES;
            return name_only_;
        case State::BETWEEN_ENTRIES:
            if (character_ == COMMENT) {
                in_comment_ = true;
            } else if (!is_space(character_)) {
                start_key();
            }

            return false;
        case State::KEY:
            if (is_space(character_)) {
                buffer_[position_] = 0;  // the key ends in place
                state_ = State::AFTER_KEY;
            }

            return false;
        case State::AFTER_KEY:
            if (character_ == QUOTE) {
                ++quoted_pieces_;
                state_ = State::QUOTED;
            } else if (character_ == COMMENT) {
                in_comment_ = true;
            } else if (!is_space(character_)) {
                register_key();
                start_key();
            }

            return false;
        case State::QUOTED:
            return quoted();
        case State::ESCAPE:
            return escape();
        default:  // State::CONDITIONAL
            return conditional();
        }
    }

    std::expected<bool, LanguageFailure> quoted() {
        if (character_ == QUOTE) {
            state_ = State::AFTER_KEY;
        } else if (character_ == BACKSLASH) {
            state_ = State::ESCAPE;
        } else if (character_ == CARRIAGE_RETURN || character_ == LINE_FEED) {
            return fail(LanguageError::UNTERMINATED_STRING);
        } else {
            append_text();

            if (character_ == 0) {
                note(LanguageWarning::NUL_IN_VALUE);
            }

            if (character_ == COMMA && else_armed_) {
                append(code(LanguageCode::ELSE));
                else_armed_ = false;

                if (out_.entries.size() != armed_entry_) {
                    note(LanguageWarning::ELSE_CROSSES_ENTRY);
                }
            }
        }

        return false;
    }

    std::expected<bool, LanguageFailure> escape() {
        state_ = State::QUOTED;
        const auto argument = static_cast<std::uint8_t>(character_ - '1');

        if (character_ == QUOTE || character_ == BACKSLASH) {
            append(character_);
        } else if (character_ == 'n') {
            append(code(LanguageCode::LINE_BREAK));
        } else if (character_ == 'm') {
            append(code(LanguageCode::SOFT_BREAK));
        } else if (character_ == '_') {
            append(code(LanguageCode::NO_BREAK_SPACE));
        } else if (argument <= code(LanguageCode::ARGUMENT_9) - code(LanguageCode::ARGUMENT_1)) {
            append(static_cast<std::uint8_t>(code(LanguageCode::ARGUMENT_1) + argument));
        } else if (character_ == ',') {
            append(code(LanguageCode::ITEM_SEPARATOR));
        } else if (character_ == '{') {
            state_ = State::CONDITIONAL;
            else_armed_ = false;
            conditional_start_ = position_ + 1;
        } else if (character_ == ':') {
            append(code(LanguageCode::ELSE));
        } else if (character_ == '}') {
            append(code(LanguageCode::END_IF));
        } else if (character_ == 'I') {
            append(code(LanguageCode::GRAMMAR_SUFFIX));
        } else {
            return fail(LanguageError::UNKNOWN_ESCAPE_SEQUENCE);
        }

        return false;
    }

    // The operator is the raw bytes from '{' to the first digit 0-9 or A-F.
    std::expected<bool, LanguageFailure> conditional() {
        const bool digit = (character_ >= '0' && character_ <= '9') || (character_ >= 'A' && character_ <= 'F');
        if (!digit) {
            if (!std::string_view("<>=+-").contains(static_cast<char>(character_))) {
                return fail(LanguageError::UNKNOWN_CHARACTER_IN_CONDITIONAL);
            }

            return false;
        }

        std::string operation;

        for (std::size_t index = conditional_start_; index < position_; ++index) {
            operation.push_back(static_cast<char>(buffer_[index]));
        }

        if (operation == "<") {
            append(code(LanguageCode::IF_VERSION_BELOW));
        } else if (operation == ">=") {
            append(code(LanguageCode::IF_VERSION_BELOW));
            arm_else();
        } else if (operation == "+") {
            append(code(LanguageCode::IF_COMPATIBLE));
        } else if (operation == "-") {
            append(code(LanguageCode::IF_COMPATIBLE));
            arm_else();
        } else {
            return fail(LanguageError::UNKNOWN_CONDITIONAL);
        }

        append(character_);
        state_ = State::QUOTED;
        return false;
    }

    void arm_else() {
        else_armed_ = true;
        armed_entry_ = out_.entries.size();
    }

    std::vector<std::uint8_t> buffer_;
    bool name_only_ = false;
    LanguageFile out_;
    std::uint32_t mark_ = 1;
    std::size_t position_ = 0;
    std::uint8_t decoder_ = DECODER_ACCEPT;
    std::uint32_t code_point_ = 0;
    std::uint8_t character_ = 0;
    std::uint32_t line_ = 1;
    bool in_comment_ = false;
    bool else_armed_ = false;
    std::size_t armed_entry_ = 0;
    State state_ = State::BYTE_ORDER_MARK;
    std::size_t key_start_ = 0;
    std::uint32_t key_line_ = 0;
    std::uint32_t quoted_pieces_ = 0;
    std::size_t conditional_start_ = 0;
};

std::expected<LanguageFile, LanguageFailure> parse(std::span<const std::uint8_t> file, bool name_only) {
    if (file.empty()) {
        return std::unexpected(LanguageFailure{LanguageError::EMPTY_FILE, 0});
    }

    if (name_only) {
        file = file.first(std::min(file.size(), LANGUAGE_NAME_READ_LIMIT));
    }

    return Parser(file, name_only).run();
}

// strtol(text, nullptr, 16), saturating.
std::int64_t parse_hex(std::string_view text) {
    std::size_t position = 0;
    while (position < text.size() && is_space(static_cast<std::uint8_t>(text[position]))) {
        ++position;
    }

    bool negative = false;

    if (position < text.size() && (text[position] == '+' || text[position] == '-')) {
        negative = text[position++] == '-';
    }

    if (text.substr(position, 2) == "0x" || text.substr(position, 2) == "0X") {
        position += 2;
    }

    std::int64_t value = 0;

    for (; position < text.size(); ++position) {
        const char digit = text[position];
        int number = 0;
        if (digit >= '0' && digit <= '9') {
            number = digit - '0';
        } else if (digit >= 'a' && digit <= 'f') {
            number = digit - 'a' + 10;
        } else if (digit >= 'A' && digit <= 'F') {
            number = digit - 'A' + 10;
        } else {
            break;
        }

        value = std::min<std::int64_t>(value * HEX_BASE + number, std::int64_t{1} << 40);
    }

    value = negative ? -value : value;
    return std::clamp<std::int64_t>(value, std::numeric_limits<std::int32_t>::min(),
                                    std::numeric_limits<std::int32_t>::max());
}

// The game's join: a backslash unless the folder ends in one or in '/', or
// is empty (an empty folder is skipped).
std::string join_path(std::string_view folder, std::string_view name) {
    std::string path(folder);
    if (!path.empty() && path.back() != '\\' && path.back() != '/') {
        path.push_back('\\');
    }

    path += name;
    return path;
}

std::vector<std::string> effective_folders(std::span<const std::string> search_folders) {
    if (!search_folders.empty()) {
        return {search_folders.begin(), search_folders.end()};
    }

    return {std::string(LANGUAGE_DATA_FOLDER), std::string(LANGUAGE_USER_FOLDER)};
}

}  // namespace

std::span<const std::string_view, LANGUAGE_STRING_COUNT> language_keys() { return language_data::keys(); }

std::string_view language_key(LanguageString id) { return language_data::keys()[std::to_underlying(id)]; }

std::optional<LanguageString> find_language_string(std::string_view key) {
    const auto ids = language_data::sorted_ids();
    const auto keys = language_data::keys();
    const auto found = std::ranges::lower_bound(ids, key, std::less<>{}, [&](std::uint16_t id) { return keys[id]; });
    if (found == ids.end() || keys[*found] != key) {
        return std::nullopt;
    }

    return static_cast<LanguageString>(*found);
}

std::uint8_t to_internal_char(std::uint16_t code_point) {
    if (code_point < ASCII_END) {
        return static_cast<std::uint8_t>(code_point);
    }

    if (code_point < LATIN1_END) {
        const bool kept =
            code_point >= LATIN1_KEPT_FROM || std::ranges::find(LATIN1_KEPT, code_point) != LATIN1_KEPT.end();
        return kept ? static_cast<std::uint8_t>(code_point) : code(LanguageCode::UNMAPPED);
    }

    if (code_point >= SPECIAL_FIRST && code_point <= SPECIAL_LAST) {
        return language_data::special_letters()[static_cast<std::size_t>(code_point - SPECIAL_FIRST)];
    }

    if (code_point >= CYRILLIC_FIRST && code_point <= CYRILLIC_LAST) {
        return language_data::cyrillic()[static_cast<std::size_t>(code_point - CYRILLIC_FIRST)];
    }

    if (code_point == CAPITAL_YO) {
        return CAPITAL_E_DIAERESIS;
    }

    if (code_point == SMALL_YO) {
        return SMALL_E_DIAERESIS;
    }

    return code(LanguageCode::UNMAPPED);
}

std::string language_error_text(const LanguageFailure& failure) {
    if (failure.error == LanguageError::EMPTY_FILE) {
        return std::string(error_reason(failure.error));
    }

    return "Error on line " + std::to_string(failure.line) + ": " + std::string(error_reason(failure.error));
}

std::string_view LanguageFile::name() const { return c_string(strings, name_offset); }

std::string_view LanguageFile::value(const LanguageEntry& entry) const { return c_string(strings, entry.offset); }

std::expected<LanguageFile, LanguageFailure> read_language_file(std::span<const std::uint8_t> file) {
    return parse(file, false);
}

std::string read_language_name(std::span<const std::uint8_t> file) {
    const auto parsed = parse(file, true);
    if (!parsed) {
        return {};
    }

    return std::string(parsed->name());
}

LanguageTable::LanguageTable(LanguageFile file) : file_(std::move(file)) {
    for (const LanguageEntry& entry : file_.entries) {
        const auto id = find_language_string(entry.key);
        if (!id) {
            unknown_keys_.push_back(entry.key);
            continue;
        }

        std::uint32_t& offset = offsets_[std::to_underlying(*id)];
        if (offset != 0) {
            repeated_keys_.push_back(*id);
        }

        offset = entry.offset;
    }
}

std::optional<std::string_view> LanguageTable::find(LanguageString id) const {
    const std::uint32_t offset = offsets_[std::to_underlying(id)];
    if (offset == 0) {
        return std::nullopt;
    }

    return c_string(file_.strings, offset);
}

std::string_view localized_string(LanguageString id, const LanguageTable* current, const LanguageTable* english) {
    for (const LanguageTable* table : {current, english}) {
        if (table == nullptr) {
            continue;
        }

        if (const auto found = table->find(id)) {
            return *found;
        }
    }

    return language_key(id);
}

std::string base_language_path(std::span<const std::string> search_folders) {
    // "%s\\%s": always a backslash.
    return effective_folders(search_folders).front() + "\\" + std::string(BASE_LANGUAGE) + ".txt";
}

LanguageCandidates language_file_candidates(std::string_view stem, std::span<const std::string> search_folders) {
    const std::vector<std::string> folders = effective_folders(search_folders);
    const std::string file = std::string(stem) + ".txt";
    LanguageCandidates candidates;
    for (std::size_t index = folders.size(); index-- > 1;) {
        candidates.if_present.push_back(join_path(folders[index], file));
    }

    if (stem != BASE_LANGUAGE) {
        candidates.otherwise = join_path(folders.front(), file);
    }

    return candidates;
}

std::string apply_conditionals(std::string_view value, std::int32_t engine_version, bool compatibility_flag) {
    std::string work(value);
    work.push_back('\0');
    std::vector<bool> conditions{true};
    std::string out;
    std::size_t position = 0;
    while (work[position] != '\0') {
        const auto byte = static_cast<std::uint8_t>(work[position]);
        if (byte == code(LanguageCode::IF_VERSION_BELOW) || byte == code(LanguageCode::IF_COMPATIBLE)) {
            const std::size_t start = position + 1;
            const std::size_t comma_at = work.find(',', start);
            if (comma_at != std::string::npos && work.find('\0', start) > comma_at) {
                work[comma_at] = '\0';  // before the number is checked
                const std::int64_t number = parse_hex(std::string_view(work).substr(start, comma_at - start));
                const bool not_saturated = number != std::numeric_limits<std::int32_t>::max();
                if (byte == code(LanguageCode::IF_VERSION_BELOW) && number > 0 && not_saturated) {
                    conditions.push_back(engine_version < number);
                    position = comma_at + 1;
                    continue;
                }

                if (byte == code(LanguageCode::IF_COMPATIBLE) && number >= 0 && not_saturated) {
                    conditions.push_back(number == 0 && compatibility_flag);
                    position = comma_at + 1;
                    continue;
                }
            }

            work[position] = byte == code(LanguageCode::IF_VERSION_BELOW) ? '<' : '+';  // printed as text
            continue;
        }

        if (byte == code(LanguageCode::ELSE)) {
            conditions.back() = !conditions.back();  // the root too: the rest is hidden
            ++position;
            continue;
        }

        if (byte == code(LanguageCode::END_IF)) {
            if (conditions.size() <= 1) {
                work[position] = '}';
                continue;
            }

            conditions.pop_back();
            ++position;
            continue;
        }

        if (conditions.back()) {
            out.push_back(work[position]);
        }

        ++position;
    }

    return out;
}

std::vector<std::string_view> split_items(std::string_view value) {
    const char separator = static_cast<char>(code(LanguageCode::ITEM_SEPARATOR));
    while (!value.empty() && value.back() == separator) {
        value.remove_suffix(1);
    }

    std::vector<std::string_view> items;

    while (true) {
        const std::size_t at = value.find(separator);
        items.push_back(value.substr(0, at));

        if (at == std::string_view::npos) {
            return items;
        }

        value.remove_prefix(at + 1);
    }
}

GrammarSets grammar_sets(const LanguageTable* current, const LanguageTable* english) {
    GrammarSets sets;

    for (const char byte : localized_string(LanguageString::VOWELS, current, english)) {
        sets.vowels.set(static_cast<std::uint8_t>(byte));
    }

    for (const char byte : localized_string(LanguageString::CONSONANTS, current, english)) {
        sets.consonants.set(static_cast<std::uint8_t>(byte));
    }

    return sets;
}

std::string fill_arguments(std::string_view value, std::span<const std::string_view> arguments,
                           const GrammarSets& grammar) {
    std::string out;

    for (const char character : value) {
        const auto byte = static_cast<std::uint8_t>(character);
        const auto slot = static_cast<std::uint8_t>(byte - code(LanguageCode::ARGUMENT_1));
        if (slot < FILLED_ARGUMENTS) {
            if (slot < arguments.size()) {
                out += arguments[slot];
            } else {
                out.push_back(MISSING_ARGUMENT);
            }
        } else if (byte == code(LanguageCode::GRAMMAR_SUFFIX)) {
            if (out.empty()) {
                out.push_back(GRAMMAR_OTHERWISE);
                continue;
            }

            const auto previous = static_cast<std::uint8_t>(out.back());
            if (grammar.vowels.test(previous)) {
                continue;
            }

            out.push_back(grammar.consonants.test(previous) ? GRAMMAR_AFTER_CONSONANT : GRAMMAR_OTHERWISE);
        } else {
            out.push_back(character);
        }
    }

    return out;
}

}  // namespace wh::assets
