// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line's host in a match this machine plays (controls::ChatHost): the
// line's fonts and its width as the match's setup picks them for the screen,
// measured in the match's fonts, and the system's clipboard.
//
// The line's fonts are the screen's (renderer::match_view::chat_fonts), and
// its width the chat layout's (renderer::match_view's chat_layout.hh).
#pragma once

#include <wh/controls/engine/chat_line.hh>
#include <wh/renderer/match_view/hud/chat_layout.hh>
#include <wh/renderer/match_view/text/font_driver.hh>

#include <cstdint>
#include <string>
#include <string_view>

namespace wh::game {

class ScreenChatHost final : public controls::ChatHost {
public:
    // The line on a screen of the size, measured in `fonts`, which outlive
    // it.
    ScreenChatHost(std::int32_t screen_width, std::int32_t screen_height,
                   const renderer::match_view::FontTextDriver& fonts);
    ScreenChatHost(const ScreenChatHost&) = delete;
    ScreenChatHost& operator=(const ScreenChatHost&) = delete;
    ScreenChatHost(ScreenChatHost&&) = delete;
    ScreenChatHost& operator=(ScreenChatHost&&) = delete;
    ~ScreenChatHost() = default;

    // The screen is `screen_width` wide from now on: the entry line as wide
    // as the chat band's; its fonts stay the first height's.
    void refit(std::int32_t screen_width) {
        line_width_ = renderer::match_view::chat_line_width(screen_width, screen_height_);
    }

    // The chat's font has a width for the character.
    [[nodiscard]] bool has_glyph(std::uint8_t character) const override;
    // The text measured in the entry line's font, as the line's scroll asks it.
    [[nodiscard]] std::int32_t width(std::string_view text) const override;

    [[nodiscard]] std::int32_t line_width() const override { return line_width_; }

    [[nodiscard]] std::u32string clipboard() const override;

private:
    const renderer::match_view::FontTextDriver& fonts_;
    std::int32_t screen_height_ = 0;
    std::int32_t line_font_ = 0;
    std::int32_t chat_font_ = 0;
    std::int32_t line_width_ = 0;
};

}  // namespace wh::game
