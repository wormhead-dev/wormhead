// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/menu_clouds.hh>

#include <wh/math/fixed.hh>
#include <wh/renderer/art/sky_gradient.hh>
#include <wh/sim/effects/decor_scatter.hh>
#include <wh/sim/effects/decor_step.hh>
#include <wh/sim/state/decor.hh>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace wh::game {

namespace {

using math::Fixed;

constexpr std::int32_t MAP_MARGIN = 128;

Fixed map_left() { return Fixed::from_int(-MAP_MARGIN); }

Fixed map_right(std::int32_t width) { return Fixed::from_int(width + MAP_MARGIN); }

}  // namespace

MenuClouds::MenuClouds(std::int32_t width)
    : blocks_(sim::scatter_decor(map_left(), map_right(width), renderer::STOCK_MAP_HEIGHT, false))
    , width_(width) {}

void MenuClouds::step() {
    for (sim::DecorBlock& block : blocks_) {
        sim::step_decor(block, map_left(), map_right(width_));
    }
}

void MenuClouds::resize(std::int32_t width) { width_ = width; }

std::vector<std::uint16_t> MenuClouds::sprites() const {
    std::vector<std::uint16_t> sprites;

    for (const sim::DecorBlock& block : blocks_) {
        const auto sprite = static_cast<std::uint16_t>(block.sprite);
        if (!std::ranges::contains(sprites, sprite)) {
            sprites.push_back(sprite);
        }
    }

    return sprites;
}

std::int32_t MenuClouds::band_top() const { return blocks_.empty() ? 0 : blocks_.front().y.whole(); }

}  // namespace wh::game
