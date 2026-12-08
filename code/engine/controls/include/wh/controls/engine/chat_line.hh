// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line: open or shut, the history shown or not, how many lines each
// shows, its places in the focus stacks, and the line being typed with its
// cursor. The text is WA's internal charset, one byte a character. The front
// end reads it to draw the chat panel; what the line asks of it (its font, the
// clipboard) goes through a ChatHost.
#pragma once

#include <wh/controls/focus/focus_handle.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace wh::controls {

// What the chat line asks of the front end (the engine's fonts and the
// system's clipboard).
class ChatHost {
public:
    ChatHost() = default;
    ChatHost(const ChatHost&) = delete;
    ChatHost& operator=(const ChatHost&) = delete;
    ChatHost(ChatHost&&) = delete;
    ChatHost& operator=(ChatHost&&) = delete;

    // The chat's font draws the character.
    [[nodiscard]] virtual bool has_glyph(std::uint8_t character) const = 0;
    // The entry line's font measures the text, in pixels...
    [[nodiscard]] virtual std::int32_t width(std::string_view text) const = 0;
    // ...against the line's own width (its buffer's).
    [[nodiscard]] virtual std::int32_t line_width() const = 0;
    // The clipboard's text, for Shift+Insert or Ctrl+V.
    [[nodiscard]] virtual std::u32string clipboard() const = 0;

protected:
    ~ChatHost() = default;
};

// A participant, as the chat names and reaches them (the settings' records
// alone, or the network's records over them).
struct ChatPeer {
    std::string name{};  // the internal charset, as the commands match it
    bool connected = true;
};

struct ChatLine {
    // The most lines either shows.
    static constexpr std::int32_t MOST_LINES = 32;
    // The entry line's characters.
    static constexpr std::size_t CAPACITY = 280;
    // The participants a match has room for, and the F-keys' targets.
    static constexpr std::size_t PEER_SLOTS = 13;
    static constexpr std::size_t TARGET_KEYS = 12;
    // A target from here on is an alliance's group, red to cyan.
    static constexpr std::int32_t FIRST_GROUP = 16;
    static constexpr std::int32_t GROUP_COUNT = 6;

    bool open = false;
    bool history = false;             // the messages so far shown
    std::int32_t open_lines = 0;      // lines shown while it is open
    std::int32_t history_lines = 0;   // lines shown with the history
    std::int32_t fewest_lines = 0;
    // Set as the match starts; a network match opens the line on its first
    // frame, any other clears its entry line.
    bool start_request = true;
    FocusHandle keyboard;  // at 5
    FocusHandle pointer;   // at 3

    // The entry line: the text, the cursor and the first character shown.
    std::string text;
    std::size_t cursor = 0;
    std::size_t first_shown = 0;

    // The participants by number; the F-keys' targets (a participant, a group
    // from first_group, or -1); the participants this machine listens to (Ctrl
    // with their F-key toggles it); the groups this machine's participant may
    // write to (by participant, a bit by group).
    std::array<ChatPeer, PEER_SLOTS> peers{};
    std::size_t peer_count = 0;
    std::array<std::int32_t, TARGET_KEYS> targets{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    std::array<bool, PEER_SLOTS> listening{true, true, true, true, true, true, true,
                                           true, true, true, true, true, true};
    std::uint32_t groups = 0;

    // The messages sent, to all and as actions, whispered and to a group.
    std::uint32_t sent = 0;
    std::uint32_t whispered = 0;
    std::uint32_t sent_to_groups = 0;

    // What the chat's own commands switch: /h2so4 and /h2o, /boing and /arrows
    // (the crate finder).
    bool acid_water = false;
    bool boing_sound = false;
    bool crate_finder = false;
};

}  // namespace wh::controls
