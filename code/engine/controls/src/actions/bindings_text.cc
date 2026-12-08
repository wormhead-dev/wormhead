// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/bindings_text.hh>

#include <wh/controls/events/control_name.hh>
#include <wh/ids/ascii.hh>

#include <array>
#include <bitset>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::controls {

namespace {

// A trigger's three modifiers, by their place in `modifier_words`.
constexpr std::array<Modifier Trigger::*, 3> MODIFIER_FIELDS{&Trigger::shift, &Trigger::ctrl, &Trigger::alt};

struct ModifierWord {
    std::string_view word;
    std::size_t field;  // in modifier_fields
    Modifier modifier;
};

// The longer words first, so "NoShift+" is not read as an unknown control.
constexpr std::array<ModifierWord, 6> MODIFIER_WORDS{{
    {.word = "NoShift+", .field = 0, .modifier = Modifier::UP},
    {.word = "NoCtrl+", .field = 1, .modifier = Modifier::UP},
    {.word = "NoAlt+", .field = 2, .modifier = Modifier::UP},
    {.word = "Shift+", .field = 0, .modifier = Modifier::DOWN},
    {.word = "Ctrl+", .field = 1, .modifier = Modifier::DOWN},
    {.word = "Alt+", .field = 2, .modifier = Modifier::DOWN},
}};

constexpr std::string_view SPACES = " \t";

// The text without the spaces around it, and where it starts in `text`.
struct Piece {
    std::string_view text;
    std::size_t offset = 0;
};

[[nodiscard]] Piece trimmed(std::string_view text, std::size_t offset) {
    const std::size_t first = text.find_first_not_of(SPACES);
    if (first == std::string_view::npos) {
        return {.text = {}, .offset = offset + text.size()};
    }

    const std::size_t last = text.find_last_not_of(SPACES);
    return {.text = text.substr(first, last - first + 1), .offset = offset + first};
}

class Parser {
public:
    std::expected<BindingSet, BindingsError> parse(std::string_view text) {
        std::size_t start = 0;
        while (start <= text.size()) {
            ++line_;
            std::size_t end = text.find('\n', start);
            if (end == std::string_view::npos) {
                end = text.size();
            }

            std::string_view line = text.substr(start, end - start);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }

            if (auto error = parse_line(line)) {
                return std::unexpected(*error);
            }

            start = end + 1;
        }

        return std::move(set_);
    }

private:
    [[nodiscard]] BindingsError error(BindingsErrorKind kind, std::size_t offset) const {
        return {.kind = kind, .line = line_, .column = offset + 1};
    }

    std::optional<BindingsError> parse_line(std::string_view line) {
        const Piece piece = trimmed(line, 0);
        if (piece.text.empty() || piece.text.front() == '#') {
            return std::nullopt;
        }

        if (piece.text.front() == '[') {
            return parse_section(piece);
        }

        return parse_binding(line, piece);
    }

    std::optional<BindingsError> parse_section(const Piece& piece) {
        if (piece.text.back() != ']') {
            return error(BindingsErrorKind::UNCLOSED_SECTION, piece.offset);
        }

        const Piece name = trimmed(piece.text.substr(1, piece.text.size() - 2), piece.offset + 1);
        section_ = context_named(ids::ascii_lowered(name.text));

        if (!section_) {
            return error(BindingsErrorKind::UNKNOWN_SECTION, name.offset);
        }

        return std::nullopt;
    }

    std::optional<BindingsError> parse_binding(std::string_view line, const Piece& piece) {
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            return error(BindingsErrorKind::MISSING_EQUALS, piece.offset);
        }

        const Piece name = trimmed(line.substr(0, equals), 0);
        const std::optional<Action> action = action_named(ids::ascii_lowered(name.text));
        if (!action) {
            return error(BindingsErrorKind::UNKNOWN_ACTION, name.offset);
        }

        if (!section_) {
            return error(BindingsErrorKind::ACTION_BEFORE_SECTION, name.offset);
        }

        if (context_of(*action) != *section_) {
            return error(BindingsErrorKind::ACTION_IN_OTHER_SECTION, name.offset);
        }

        if (bound_.test(std::to_underlying(*action))) {
            return error(BindingsErrorKind::DUPLICATE_ACTION, name.offset);
        }

        bound_.set(std::to_underlying(*action));

        auto triggers = parse_list(line, equals + 1);
        if (!triggers) {
            return triggers.error();
        }

        set_.bind(*action, std::move(*triggers));
        return std::nullopt;
    }

public:
    // The triggers of `line` from `list_start`, comma by comma; none when
    // only spaces follow.
    [[nodiscard]] std::expected<std::vector<Trigger>, BindingsError> parse_list(std::string_view line,
                                                                                std::size_t list_start) const {
        std::vector<Trigger> triggers;

        if (trimmed(line.substr(list_start), list_start).text.empty()) {
            return triggers;
        }

        std::size_t start = list_start;

        while (true) {
            std::size_t comma = line.find(',', start);
            if (comma == std::string_view::npos) {
                comma = line.size();
            }

            const Piece item = trimmed(line.substr(start, comma - start), start);
            auto trigger = parse_trigger(item);
            if (!trigger) {
                return std::unexpected(trigger.error());
            }

            triggers.push_back(*trigger);

            if (comma == line.size()) {
                return triggers;
            }

            start = comma + 1;
        }
    }

    // The text read next is the first line.
    void start_line() { line_ = 1; }

private:
    [[nodiscard]] std::expected<Trigger, BindingsError> parse_trigger(const Piece& item) const {
        if (item.text.empty()) {
            return std::unexpected(error(BindingsErrorKind::EMPTY_TRIGGER, item.offset));
        }

        Trigger trigger;
        std::bitset<3> seen;
        std::string_view rest = item.text;
        std::size_t offset = item.offset;
        bool more = true;
        while (more) {
            more = false;

            for (const ModifierWord& entry : MODIFIER_WORDS) {
                if (!ids::starts_with_ignoring_case(rest, entry.word)) {
                    continue;
                }

                if (seen.test(entry.field)) {
                    return std::unexpected(error(BindingsErrorKind::DUPLICATE_MODIFIER, offset));
                }

                seen.set(entry.field);
                trigger.*MODIFIER_FIELDS[entry.field] = entry.modifier;
                rest.remove_prefix(entry.word.size());
                offset += entry.word.size();
                more = true;
                break;
            }
        }

        const std::optional<Control> control = control_named(rest);
        if (!control) {
            return std::unexpected(error(BindingsErrorKind::UNKNOWN_CONTROL, offset));
        }

        trigger.control = *control;
        return trigger;
    }

    BindingSet set_;
    std::bitset<ACTION_COUNT> bound_;
    std::optional<Context> section_;
    std::size_t line_ = 0;
};

[[nodiscard]] std::string_view modifier_text(Modifier modifier, std::string_view down, std::string_view up) {
    if (modifier == Modifier::DOWN) {
        return down;
    }

    return modifier == Modifier::UP ? up : std::string_view{};
}

}  // namespace

std::expected<BindingSet, BindingsError> parse_bindings(std::string_view text) { return Parser{}.parse(text); }

std::expected<std::vector<Trigger>, BindingsError> parse_triggers(std::string_view text) {
    Parser parser;
    parser.start_line();
    return parser.parse_list(text, 0);
}

std::string triggers_text(std::span<const Trigger> triggers) {
    std::string text;
    std::string_view separator;

    for (const Trigger& trigger : triggers) {
        text += separator;
        text += trigger_text(trigger);
        separator = ", ";
    }

    return text;
}

std::string trigger_text(const Trigger& trigger) {
    std::string text;
    text += modifier_text(trigger.shift, "Shift+", "NoShift+");
    text += modifier_text(trigger.ctrl, "Ctrl+", "NoCtrl+");
    text += modifier_text(trigger.alt, "Alt+", "NoAlt+");
    text += control_name(trigger.control);
    return text;
}

std::string print_bindings(const BindingSet& set) {
    std::string text;

    for (std::size_t context = 0; context < CONTEXT_COUNT; ++context) {
        bool header = false;

        for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
            const auto action = static_cast<Action>(index);
            if (std::to_underlying(context_of(action)) != context) {
                continue;
            }

            if (!header) {
                if (!text.empty()) {
                    text += '\n';
                }

                text += '[';
                text += context_name(static_cast<Context>(context));
                text += "]\n";
                header = true;
            }

            text += action_name(action);
            text += " =";

            if (!set.triggers(action).empty()) {
                text += ' ';
                text += triggers_text(set.triggers(action));
            }

            text += '\n';
        }
    }

    return text;
}

}  // namespace wh::controls
