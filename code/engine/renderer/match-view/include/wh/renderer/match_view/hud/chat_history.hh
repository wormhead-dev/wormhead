// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat history: the picture of the lines so far (the
// chat column less 7 wide and 64 lines and 2 tall) that the chat panel copies
// in, each new line posted at its foot as the game draws it; and the words a
// chat line is shown in, for each line the engine takes.
//
// Not here: a posted line's copies to the game's log and to a network peer, and
// the chat's flood guard, which mutes another participant's fifth line within a
// second of the clock: an offline match's lines are all this machine's
// participant's.
#pragma once

#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/command.hh>
#include <wh/sim/messages/chat_line.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::renderer::match_view {

// The history picture's size for the chat column and the HUD's cell, as the
// match's setup makes it.
struct ChatHistorySize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const ChatHistorySize&, const ChatHistorySize&) = default;
};

[[nodiscard]] ChatHistorySize chat_history_size(std::int32_t column_width, std::int32_t cell);

// A posted line's drawing: the text (cut to 559 bytes with the time's prefix
// before it) goes in at the picture's foot, the picture scrolled up a line
// (`line_height`) and its last rows cleared to `background` first; what does
// not fit goes on the next lines, indented by three spaces of the font. Each
// line moves the history's shown top up a line, not past 0; the top is
// returned. A line drawn short of its first character (no font, or too narrow a
// picture) ends it.
[[nodiscard]] std::int32_t post_history_line(renderer::IndexedSurface& history, TextDriver& text, std::int32_t font,
                                             std::string_view prefix, std::string_view line, std::int32_t line_height,
                                             std::int32_t background, std::int32_t top);

// The engine's chat fonts, as the match's setup sets them for the screen's
// height.
struct ChatFonts {
    std::int32_t everyone = 0;       // a line for all, or to another
    std::int32_t whisper_sent = 0;   // this participant's to one other
    std::int32_t blue = 0;           // group 20, and a played-back whisper
    std::int32_t whisper_heard = 0;  // one other's to this participant; group 17
    std::int32_t notice = 0;         // a line from no participant; group 19
    std::int32_t action = 0;         // an action (target -2); group 18
    std::int32_t red = 0;            // group 16
    std::int32_t cyan = 0;           // group 21

    friend constexpr bool operator==(const ChatFonts&, const ChatFonts&) = default;
};

// The tall set for the tall chat (chat_layout.hh).
[[nodiscard]] ChatFonts chat_fonts(std::int32_t screen_height);

// A command 15 as the engine hands it to the chat: its three words and the text
// after them (the internal charset, to its NUL or the command's end); nothing
// for another command.
struct HeardLine {
    sim::ChatLine line{};
    std::string text;

    friend bool operator==(const HeardLine&, const HeardLine&) = default;
};

[[nodiscard]] std::optional<HeardLine> heard_line(const sim::Command& command);

// The settings' participants' names (as many as the settings count), each to
// its NUL, in the internal charset.
[[nodiscard]] std::vector<std::string> chat_names(const sim::SettingsBlock& settings);

// Whom the lines are between: the settings' participants' names (the internal
// charset), this machine's, whom it listens to, the groups it may read (a bit
// by group from 16), and whether a recording plays.
struct ChatPeople {
    std::span<const std::string_view> names{};
    std::int32_t local = 0;
    std::span<const bool> listening{};
    std::uint32_t groups = 0;
    bool playing_back = false;
    // The language file's GAME 1721, shown for a group's line this
    // participant may not read.
    std::string_view other_group{};
};

// A line as the history shows it, in its font; `whispered_to_us` when it is one
// other participant's to this one, which the game also tells the front end.
struct ChatWords {
    std::int32_t font = 0;
    std::string text;
    bool whispered_to_us = false;

    friend bool operator==(const ChatWords&, const ChatWords&) = default;
};

// Nothing for a participant this machine does not listen to, or a line to
// another participant from neither this one nor shown as from it.
[[nodiscard]] std::optional<ChatWords> chat_words(const sim::ChatLine& line, std::string_view text,
                                                  const ChatPeople& people, const ChatFonts& fonts);

}  // namespace wh::renderer::match_view
