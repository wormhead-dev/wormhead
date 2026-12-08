// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/page_box.hh>

#include <cstdint>
#include <optional>
#include <string_view>

namespace wh::app {

// The class every page has while the Game page's rows keep left of a stage.
inline constexpr std::string_view STAGE_CLASS = "staged";

// Where the stage's picture shows on the screen: its top left corner, and
// how many of the screen's pixels each of its pixels takes.
struct StagePlace {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t scale = 0;

    friend bool operator==(const StagePlace&, const StagePlace&) = default;
};

// Whether the stage shows in `room`, the room a page keeps for it: not in
// one it doesn't fit at 2 pixels a pixel.
[[nodiscard]] bool stage_fits(const rmlui::PageBox& room);

// The most pixels a pixel the stage shows at on a screen `width` by
// `height`: three of the sky's (game::scene_picture), so the worm keeps its
// size beside the clouds on every screen, and is never under 3.
[[nodiscard]] std::int32_t most_stage_scale(std::int32_t width, std::int32_t height);

// The stage's place in `room`: in its middle, at the most whole pixels a
// pixel it fits at, no more than `most_scale` and never under 2, so every
// pixel of it is the same square. None in a room it doesn't fit.
[[nodiscard]] std::optional<StagePlace> stage_place(const rmlui::PageBox& room, std::int32_t most_scale);

}  // namespace wh::app
