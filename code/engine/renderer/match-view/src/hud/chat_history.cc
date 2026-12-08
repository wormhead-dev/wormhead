// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/chat_history.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/hud/chat_layout.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The history picture: the column less 7, 64 lines and 2.
constexpr std::int32_t HISTORY_INSET = 7;
constexpr std::int32_t HISTORY_LINES = 64;
constexpr std::int32_t HISTORY_MARGIN = 2;
// A posted line's buffer: 560 bytes, the last a NUL.
constexpr std::size_t POSTED_MOST = 559;
// The line's font word: bit 16 is set (the string drawing never reads it).
constexpr std::uint32_t POSTED_FLAG = 0x10000;
// A wrapped line's indent: three of the font's spaces.
constexpr std::int32_t INDENT_SPACES = 3;
constexpr std::uint8_t SPACE = ' ';
// The line's foot is 2 rows above the picture's.
constexpr std::int32_t FOOT_RISE = 2;

constexpr ChatFonts TALL_FONTS{.everyone = 16,
                               .whisper_sent = 15,
                               .blue = 13,
                               .whisper_heard = 10,
                               .notice = 12,
                               .action = 11,
                               .red = 9,
                               .cyan = 14};
constexpr ChatFonts SHORT_FONTS{
    .everyone = 8, .whisper_sent = 7, .blue = 5, .whisper_heard = 2, .notice = 4, .action = 3, .red = 1, .cyan = 6};

// Whom a line is for: -2 an action, 16 to 21 a group (red to cyan).
constexpr std::int32_t ACTION_TARGET = -2;
constexpr std::int32_t FIRST_GROUP = 16;
constexpr std::int32_t GROUP_COUNT = 6;

bool participant(const ChatPeople& people, std::int32_t index) {
    return index >= 0 && static_cast<std::size_t>(index) < people.names.size();
}

// The participants this machine listens to; one past the flags is.
bool deaf_to(const ChatPeople& people, std::int32_t index) {
    const auto at = static_cast<std::size_t>(index);
    return at < people.listening.size() && !people.listening[at];
}

// A participant's name; WA.exe reads past the records for one out of range.
std::string_view name(const ChatPeople& people, std::int32_t index) {
    return participant(people, index) ? people.names[static_cast<std::size_t>(index)] : std::string_view{};
}

std::int32_t group_font(const ChatFonts& fonts, std::int32_t group) {
    switch (group) {
    case 0:
        return fonts.red;
    case 1:
        return fonts.whisper_heard;
    case 2:
        return fonts.action;
    case 3:
        return fonts.notice;
    case 4:
        return fonts.blue;
    default:
        return fonts.cyan;
    }
}

}  // namespace

ChatHistorySize chat_history_size(std::int32_t column_width, std::int32_t cell) {
    return {.width = wrapping_sub(column_width, HISTORY_INSET),
            .height = wrapping_add(wrapping_mul(cell, HISTORY_LINES), HISTORY_MARGIN)};
}

std::optional<HeardLine> heard_line(const sim::Command& command) {
    if (command.id != sim::MessageId::CHAT) {
        return std::nullopt;
    }

    HeardLine heard{
        .line = sim::decode<sim::ChatLine>({.id = command.id, .payload = command.payload, .size = command.size}),
        .text = {}};
    const auto bytes = std::as_bytes(std::span(command.payload));
    const std::size_t end = std::min(bytes.size(), static_cast<std::size_t>(std::max(command.size, 0)));
    for (std::size_t at = sizeof(sim::ChatLine); at < end && bytes[at] != std::byte{0}; ++at) {
        heard.text.push_back(static_cast<char>(bytes[at]));
    }

    return heard;
}

std::vector<std::string> chat_names(const sim::SettingsBlock& settings) {
    const std::size_t count = std::min<std::size_t>(settings.participant_count, settings.participants.size());
    std::vector<std::string> names;
    names.reserve(count);

    for (std::size_t index = 0; index < count; ++index) {
        const auto& name = settings.participants.at(index).name;
        std::ranges::transform(name.begin(), std::ranges::find(name, std::uint8_t{0}),
                               std::back_inserter(names.emplace_back()),
                               [](std::uint8_t byte) { return static_cast<char>(byte); });
    }

    return names;
}

std::int32_t post_history_line(renderer::IndexedSurface& history, TextDriver& text, std::int32_t font,
                               std::string_view prefix, std::string_view line, std::int32_t line_height,
                               std::int32_t background, std::int32_t top) {
    std::string posted(prefix.substr(0, POSTED_MOST));
    posted += line.substr(0, POSTED_MOST - posted.size());

    // strncpy and the drawing stop at the first NUL.
    if (const std::size_t end = posted.find('\0'); end != std::string::npos) {
        posted.resize(end);
    }

    const std::int32_t width = history.width();
    const std::int32_t height = history.height();
    const std::int32_t foot = wrapping_sub(wrapping_sub(height, line_height), FOOT_RISE);
    const auto font_word = static_cast<std::int32_t>(static_cast<std::uint32_t>(font) | POSTED_FLAG);
    std::string_view rest = posted;
    std::int32_t indent = 0;
    while (!rest.empty()) {
        // The picture's own rows, a line up: never past its bytes.
        [[maybe_unused]] const auto scrolled =
            renderer::blit_rect(history, {.x = 0,
                                          .y = 0,
                                          .width = width,
                                          .height = wrapping_sub(height, line_height),
                                          .source = history.view(),
                                          .source_y = line_height});
        renderer::fill_rect_clipped(history, 0, foot, width, height, background);
        const auto drawn = text.draw_string(font_word, history, indent, foot, rest);
        if (!drawn || drawn->stopped_at == 0) {
            break;
        }

        top = std::max(wrapping_sub(top, line_height), 0);
        rest.remove_prefix(static_cast<std::size_t>(drawn->stopped_at));
        indent = wrapping_mul(text.char_advance(font, SPACE).value_or(indent), INDENT_SPACES);
    }

    return top;
}

ChatFonts chat_fonts(std::int32_t screen_height) { return tall_chat(screen_height) ? TALL_FONTS : SHORT_FONTS; }

std::optional<ChatWords> chat_words(const sim::ChatLine& line, std::string_view text, const ChatPeople& people,
                                    const ChatFonts& fonts) {
    const std::int32_t sender = line.sender;
    const std::int32_t shown_as = line.shown_as;
    const std::int32_t target = line.target;
    if (participant(people, sender) && deaf_to(people, sender)) {
        return std::nullopt;
    }

    if (people.playing_back && participant(people, target)) {
        return ChatWords{.font = fonts.blue,
                         .text = std::format("{}..{}: {}", name(people, sender), name(people, target), text)};
    }

    if (!participant(people, shown_as)) {
        if (people.playing_back && participant(people, sender)) {
            return ChatWords{.font = fonts.notice, .text = std::format("{} [{}]", name(people, sender), text)};
        }

        return ChatWords{.font = fonts.notice, .text = std::format("[{}]", text)};
    }

    if (target == ACTION_TARGET) {
        if (shown_as == sender) {
            return ChatWords{.font = fonts.action, .text = std::format("{} {}", name(people, sender), text)};
        }

        return ChatWords{.font = fonts.action,
                         .text = std::format("{{{}}} {} {}", name(people, sender), name(people, shown_as), text)};
    }

    const std::int32_t group = wrapping_sub(target, FIRST_GROUP);
    if (group >= 0 && group < GROUP_COUNT) {
        const std::int32_t font = group_font(fonts, group);

        if ((people.groups >> static_cast<std::uint32_t>(group) & 1U) == 0 && !people.playing_back) {
            return ChatWords{.font = font, .text = std::format("*{}*", people.other_group)};
        }

        if (shown_as == sender) {
            return ChatWords{.font = font, .text = std::format("<<{}>> {}", name(people, sender), text)};
        }

        return ChatWords{.font = font,
                         .text = std::format("{{{}}} <<{}>> {}", name(people, sender), name(people, shown_as), text)};
    }

    if (participant(people, target) && sender == people.local) {
        return ChatWords{.font = fonts.whisper_sent, .text = std::format("*{}* {}", name(people, target), text)};
    }

    if (target == people.local) {
        return ChatWords{.font = fonts.whisper_heard,
                         .text = std::format("<{}> {}", name(people, sender), text),
                         .whispered_to_us = true};
    }

    if (target >= 0 && sender != people.local) {
        return std::nullopt;
    }

    if (shown_as == sender) {
        return ChatWords{.font = fonts.everyone, .text = std::format("[{}] {}", name(people, sender), text)};
    }

    return ChatWords{.font = fonts.everyone,
                     .text = std::format("{{{}}} [{}] {}", name(people, sender), name(people, shown_as), text)};
}

}  // namespace wh::renderer::match_view
