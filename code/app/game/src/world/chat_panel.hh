// SPDX-License-Identifier: GPL-3.0-or-later
// The chat panel of a match this machine plays: the band the frame pulls down
// over the top of the screen while the chat line is open or its history shown,
// made of the pictures the match's setup makes for it: the history, the band,
// the players' sidebar and the line box; the band's motion
// (renderer::match_view::ChatBand); and the chat lines the engine dispatches,
// posted into the history in their words and fonts.
//
// It follows wh-controls' chat line once a frame, after the frame's keys:
// the line opened or shut, the history shown or shut or the lines either
// shows changed mark the band, and a changed text the line box.
//
// Not here: the other lines WA.exe posts into the history (the chat commands'
// replies, the network's notices), the time's prefix, the flood guard (another
// machine's fifth line within a second), the network's part of the players'
// sidebar (who lags, who has gone), and a chat key that changes nothing, which
// WA.exe also marks.
#pragma once

#include <wh/controls/engine/chat_line.hh>
#include <wh/renderer/art/ui_palette.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/chat_band.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/match_view/hud/chat_panel.hh>
#include <wh/renderer/match_view/hud/players_sidebar.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The screen the panel is on and its UI palette.
struct ChatPanelLook {
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    renderer::UiPalette ui{};
};

class ChatPanel {
public:
    // The pictures for the screen, cleared to the backdrop, and the chat line
    // as the match set it up; the line box's messages and a hidden group's line
    // in the words of `texts`. `settings` and `fonts` outlive it.
    ChatPanel(const ChatPanelLook& look, const controls::ChatLine& chat, const sim::SettingsBlock& settings,
              renderer::match_view::FontTextDriver& fonts, renderer::match_view::BoardTexts& texts);
    ChatPanel(const ChatPanel&) = delete;
    ChatPanel& operator=(const ChatPanel&) = delete;
    ChatPanel(ChatPanel&&) = delete;
    ChatPanel& operator=(ChatPanel&&) = delete;
    ~ChatPanel() = default;

    // The chat line after the frame's keys, and whether this machine's player
    // is away (MatchInput::away).
    void follow(const controls::ChatLine& chat, bool away);
    // The screen is `screen_width` wide from now on: the column, the band,
    // the line box and the history as wide, the history's lines kept from
    // its left; the sidebar, the cell and the fonts stay as the first
    // screen's height set them.
    void refit(std::int32_t screen_width);
    // The panel's part of a frame's timing at the app's `now_ms`: the cursor's
    // blink, the history's ease by the frame's `ticks` (whole 50ths of a
    // second), and the band's slide by the frame's `least` and `decay` (the
    // frame's first pair of speed factors).
    void timing(std::uint64_t now_ms, std::int32_t ticks, std::int32_t least, std::int32_t decay);
    // The lines the engine dispatched (command 15), as `chat` listens and
    // reads.
    void hear(std::span<const sim::Command> lines, const controls::ChatLine& chat);

    // The frame's band, rows from the screen's top: the history's lines while
    // it is shown, and the slide's share of the open line's.
    [[nodiscard]] std::int32_t band_rows() const;

    // The band picture's height (the view centre the frame sets for it).
    [[nodiscard]] std::int32_t band_height() const { return band_picture_.height(); }

    // The panel drawn for a band of `split` rows, the players' sidebar redrawn
    // first when due (at `frames_shown`); `band_image` names the band to the
    // driver.
    [[nodiscard]] std::expected<renderer::match_view::ChatPanelScreen, renderer::match_view::ChatPanelError> draw(
        std::int32_t split, std::int32_t frames_shown, renderer::ImageId band_image);

    // The lines posted, the oldest first, at most controls::ChatLine::
    // MOST_LINES of them, each in its font, in the internal charset.
    [[nodiscard]] std::span<const renderer::match_view::ChatWords> posted() const { return posted_; }

    [[nodiscard]] const renderer::IndexedSurface& band() const { return band_picture_; }

    [[nodiscard]] const renderer::match_view::ChatBand& motion() const { return motion_; }

private:
    // The display driver's strings in the match's fonts.
    class Text final : public renderer::match_view::ChatText, public renderer::match_view::SidebarText {
    public:
        Text(renderer::match_view::FontTextDriver& fonts, std::array<std::string, 3> messages);

        [[nodiscard]] std::string_view message(renderer::match_view::ChatMessage message) override;
        [[nodiscard]] std::optional<renderer::match_view::ChatText::Size> measure(std::int32_t font,
                                                                                  std::string_view text) override;
        [[nodiscard]] std::optional<renderer::match_view::ChatText::Size> draw(std::uint32_t font_and_flags,
                                                                               renderer::IndexedSurface& box,
                                                                               std::int32_t x, std::int32_t y,
                                                                               std::string_view text) override;
        [[nodiscard]] std::optional<renderer::match_view::SidebarText::Size> draw(std::int32_t font,
                                                                                  renderer::IndexedSurface& sidebar,
                                                                                  std::int32_t x, std::int32_t y,
                                                                                  std::string_view text) override;

    private:
        renderer::match_view::FontTextDriver& fonts_;
        std::array<std::string, 3> messages_;
    };

    void draw_sidebar();
    void post(const renderer::match_view::ChatWords& words);

    const sim::SettingsBlock& settings_;
    renderer::match_view::FontTextDriver& fonts_;
    renderer::UiPalette ui_;
    std::int32_t screen_height_ = 0;
    std::int32_t cell_ = 0;
    std::int32_t column_ = 0;
    std::int32_t sidebar_width_ = 0;
    renderer::match_view::ChatFonts chat_fonts_{};
    std::string other_group_;  // GAME 1721
    std::vector<std::string> names_;
    std::vector<std::string_view> name_views_;
    std::vector<renderer::match_view::SidebarPlayer> players_;
    std::vector<renderer::match_view::SidebarTeam> teams_;
    std::vector<std::int32_t> extra_slots_;
    Text text_;
    renderer::IndexedSurface history_;
    renderer::IndexedSurface band_picture_;
    renderer::IndexedSurface sidebar_;
    renderer::IndexedSurface box_;
    renderer::match_view::ChatLine line_;
    renderer::match_view::ChatBand motion_;
    // The chat line as last followed.
    bool open_ = false;
    bool history_shown_ = false;
    std::int32_t open_lines_ = 0;
    std::int32_t history_lines_ = 0;
    std::int32_t fewest_lines_ = 0;
    std::string typed_;
    std::size_t cursor_ = 0;
    std::size_t first_shown_ = 0;
    bool away_ = false;
    bool hinting_ = false;
    // Where the cursor's blink counts its half seconds from.
    std::uint64_t blink_mark_ms_ = 0;
    std::vector<renderer::match_view::ChatWords> posted_;
};

}  // namespace wh::game
