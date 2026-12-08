// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/board_text.hh>

#include <wh/assets/text/language_ids.hh>

#include <array>
#include <format>
#include <optional>
#include <vector>

namespace wh::renderer::match_view {

namespace {

using assets::LanguageString;
using sim::LineTextKind;

// The arguments, as the bytes of WA's templates name them (ARGUMENT_1,
// ARGUMENT_2): "+%1", "%1x %2", " (%1)", ", %1 %2", ", %1", ", %1 x%2".
constexpr std::string_view HEALTH_GAIN{"+\x11"};
constexpr std::string_view WEAPONS_TAKEN{"\x11x \x12"};
constexpr std::string_view AMMO{" (\x11)"};
constexpr std::string_view FUSE{", \x11 \x12"};
constexpr std::string_view BOUNCE{", \x11"};
constexpr std::string_view PARAMETER{", \x11 x\x12"};

// The arguments' numbers: kind 0 "%d", kind 1 "%u", kind 3 "!%d" (the plural
// form, which the text's drawing reads).
std::string signed_text(std::int32_t number) { return std::format("{}", number); }

std::string unsigned_text(std::int32_t number) { return std::format("{}", static_cast<std::uint32_t>(number)); }

std::string styled_number(std::int32_t number, sim::NumberStyle style) {
    return style == sim::NumberStyle::PLURAL ? "!" + signed_text(number) : signed_text(number);
}

// The language's string `id`, or nothing for an id past the table.
std::optional<std::string> processed(std::int32_t id, const BoardLanguage& language) {
    if (id < 0 || static_cast<std::size_t>(id) >= assets::LANGUAGE_STRING_COUNT) {
        return std::nullopt;
    }

    return assets::apply_conditionals(
        assets::localized_string(static_cast<LanguageString>(id), language.current, language.english),
        language.logic_version, false);
}

std::string name_of(const sim::LineText& text) {
    std::string name;
    for (const std::uint8_t byte : text.name) {
        if (byte == 0) {
            break;
        }

        name.push_back(static_cast<char>(byte));
    }

    return name;
}

std::string filled(std::string_view value, std::span<const std::string_view> arguments, const BoardLanguage& language) {
    return assets::fill_arguments(value, arguments, assets::grammar_sets(language.current, language.english));
}

std::string weapon_name(std::int32_t kind, const BoardLanguage& language) {
    if (kind < 0 || static_cast<std::size_t>(kind) >= language.weapon_names.size()) {
        return {};
    }

    return std::string(language.weapon_names[static_cast<std::size_t>(kind)]);
}

// The list's (draw % its length)th line, filled with the name and the number.
std::string list_line(const sim::LineText& text, const BoardLanguage& language) {
    const auto value = processed(text.id, language);
    if (!value) {
        return {};
    }

    // Never empty: a value without a separator is one item.
    const std::vector<std::string_view> items = assets::split_items(*value);
    const std::string_view line = items[(text.draw & 0xFFU) % items.size()];
    const std::string name = name_of(text);
    const std::string number = signed_text(text.number);
    const std::array<std::string_view, 2> arguments{name, number};
    return filled(line, arguments, language);
}

// The string with the name, or else the number in its style.
std::string string_line(const sim::LineText& text, const BoardLanguage& language) {
    const auto value = processed(text.id, language);
    if (!value) {
        return {};
    }

    const std::string name = name_of(text);
    const std::string argument = name.empty() ? styled_number(text.number, text.number_style) : name;
    const std::array<std::string_view, 1> arguments{argument};
    return filled(*value, arguments, language);
}

// A weapon's status line.
std::string weapon_status(const sim::LineText& text, const BoardLanguage& language) {
    std::string line = weapon_name(text.id, language);

    if (text.number > 0) {
        const std::string count = signed_text(text.number);
        line += filled(AMMO, std::array<std::string_view, 1>{count}, language);
    }

    if ((text.shown & sim::SHOWS_FUSE) != 0) {
        const std::string seconds = unsigned_text(text.fuse_seconds);
        const std::string label = processed(static_cast<std::int32_t>(LanguageString::GAME_SEC), language).value();
        line += filled(FUSE, std::array<std::string_view, 2>{seconds, label}, language);
    }

    if ((text.shown & sim::SHOWS_BOUNCE) != 0) {
        const LanguageString key =
            text.bounce == sim::Bounce::HIGH ? LanguageString::GAME_MAX_BOUNCE : LanguageString::GAME_MIN_BOUNCE;
        const std::string label = processed(static_cast<std::int32_t>(key), language).value();
        line += filled(BOUNCE, std::array<std::string_view, 1>{label}, language);
    }

    if ((text.shown & sim::SHOWS_PARAMETER) != 0) {
        const std::string label = processed(static_cast<std::int32_t>(LanguageString::GAME_HERD), language).value();
        const std::string count = signed_text(text.parameter);
        line += filled(PARAMETER, std::array<std::string_view, 2>{label, count}, language);
    }

    return line;
}

std::string health_line(const sim::LineText& text, const BoardLanguage& language) {
    const std::string number = signed_text(text.number);
    return filled(HEALTH_GAIN, std::array<std::string_view, 1>{number}, language);
}

std::string taken_line(const sim::LineText& text, const BoardLanguage& language) {
    std::string name = weapon_name(text.id, language);

    if (text.shown == 0) {
        return name;
    }

    const std::string count = signed_text(text.number);
    return filled(WEAPONS_TAKEN, std::array<std::string_view, 2>{count, name}, language);
}

}  // namespace

std::string board_text(const sim::LineText& text, const BoardLanguage& language) {
    switch (text.kind) {
    case LineTextKind::LIST:
        return list_line(text, language);
    case LineTextKind::STRING:
        return string_line(text, language);
    case LineTextKind::HEALTH_GAIN:
        return health_line(text, language);
    case LineTextKind::WEAPON_STATUS:
        return weapon_status(text, language);
    case LineTextKind::WEAPONS_TAKEN:
        return taken_line(text, language);
    case LineTextKind::NONE:
    default:
        return {};
    }
}

}  // namespace wh::renderer::match_view
