// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat layout: the cell, the players' sidebar and
// the typed line's width, short below 720 rows and tall from them.
#include <wh/renderer/match_view/hud/chat_layout.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::renderer::match_view::chat_cell;
using wh::renderer::match_view::chat_line_width;
using wh::renderer::match_view::chat_sidebar;
using wh::renderer::match_view::tall_chat;

namespace {

constexpr std::int32_t SHORT_WIDTH = 640;
constexpr std::int32_t SHORT_HEIGHT = 480;
constexpr std::int32_t TALL_WIDTH = 1280;
constexpr std::int32_t TALL_HEIGHT = 720;

}  // namespace

TEST_CASE("the chat is tall from 720 rows", "[chat-layout]") {
    CHECK_FALSE(tall_chat(TALL_HEIGHT - 1));
    CHECK(tall_chat(TALL_HEIGHT));
}

TEST_CASE("the chat's cell is 12 rows, or 16 on a tall screen", "[chat-layout]") {
    CHECK(chat_cell(TALL_HEIGHT - 1) == 12);
    CHECK(chat_cell(TALL_HEIGHT) == 16);
}

TEST_CASE("the players' sidebar is 140 columns, or 300 on a tall screen", "[chat-layout]") {
    CHECK(chat_sidebar(TALL_HEIGHT - 1) == 140);
    CHECK(chat_sidebar(TALL_HEIGHT) == 300);
}

TEST_CASE("the chat line is as wide as the screen less the players' sidebar and 3", "[chat-layout]") {
    CHECK(chat_line_width(SHORT_WIDTH, SHORT_HEIGHT) == 497);
    CHECK(chat_line_width(TALL_WIDTH, TALL_HEIGHT) == 977);
    CHECK(chat_line_width(SHORT_WIDTH - 140) == 497);
}
