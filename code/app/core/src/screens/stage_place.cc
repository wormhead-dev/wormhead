// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/stage_place.hh>

#include <wh/game/menu/menu_stage.hh>
#include <wh/game/world/scene_picture.hh>
#include <wh/rmlui/page_box.hh>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace wh::app {

namespace {

constexpr std::int32_t LEAST_SCALE = 2;
constexpr std::int32_t SKY_PIXELS_A_PIXEL = 3;

// The most whole pixels a pixel the stage fits `room` at.
std::int32_t fitted_scale(const rmlui::PageBox& room) {
    return std::min(room.width / game::MenuStage::WIDTH, room.height / game::MenuStage::HEIGHT);
}

}  // namespace

bool stage_fits(const rmlui::PageBox& room) { return fitted_scale(room) >= LEAST_SCALE; }

std::int32_t most_stage_scale(std::int32_t width, std::int32_t height) {
    return SKY_PIXELS_A_PIXEL * game::scene_picture(width, height).scale;
}

std::optional<StagePlace> stage_place(const rmlui::PageBox& room, std::int32_t most_scale) {
    if (!stage_fits(room)) {
        return std::nullopt;
    }

    const std::int32_t scale = std::min(fitted_scale(room), std::max(most_scale, LEAST_SCALE));
    return StagePlace{.left = room.left + ((room.width - (game::MenuStage::WIDTH * scale)) / 2),
                      .top = room.top + ((room.height - (game::MenuStage::HEIGHT * scale)) / 2),
                      .scale = scale};
}

}  // namespace wh::app
