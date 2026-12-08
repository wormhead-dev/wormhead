// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::ScreenChatHost: the chat line's fonts and width for the screen.
#include <match/chat_host.hh>

#include <wh/assets/text/font.hh>
#include <wh/renderer/match_view/hud/chat_layout.hh>
#include <wh/renderer/match_view/text/font_driver.hh>

#include <support/menu_font.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using wh::game::ScreenChatHost;
using wh::renderer::match_view::chat_line_width;
using wh::renderer::match_view::FONT_TABLE_SIZE;
using wh::renderer::match_view::FontTextDriver;
using wh::renderer::match_view::testing::menu_font;
using wh::renderer::match_view::testing::MENU_GLYPH_ADVANCE;

namespace {

constexpr std::int32_t SHORT_WIDTH = 640;
constexpr std::int32_t SHORT_HEIGHT = 480;
constexpr std::int32_t TALL_WIDTH = 1280;
constexpr std::int32_t TALL_HEIGHT = 720;

}  // namespace

TEST_CASE("the chat line measures in the screen's fonts, and follows its width", "[game]") {
    const wh::assets::Font font = menu_font();
    // A short screen's fonts: the line's 8 and the chat's 7.
    std::array<const wh::assets::Font*, FONT_TABLE_SIZE> fonts{};
    fonts.at(7 - 1) = &font;
    fonts.at(8 - 1) = &font;
    const FontTextDriver driver(fonts);
    ScreenChatHost host(SHORT_WIDTH, SHORT_HEIGHT, driver);
    CHECK(host.has_glyph('a'));
    CHECK_FALSE(host.has_glyph(0x01));
    CHECK(host.width("ab") == 2 * MENU_GLYPH_ADVANCE);
    CHECK(host.line_width() == chat_line_width(SHORT_WIDTH, SHORT_HEIGHT));
    host.refit(TALL_WIDTH);
    CHECK(host.line_width() == chat_line_width(TALL_WIDTH, SHORT_HEIGHT));

    // A tall screen's fonts aren't there: nothing has a glyph or a width.
    const ScreenChatHost tall(TALL_WIDTH, TALL_HEIGHT, driver);
    CHECK_FALSE(tall.has_glyph('a'));
    CHECK(tall.width("ab") == 0);
}
