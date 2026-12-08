// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/draw_layers.hh>

#include <cstdint>
#include <utility>

namespace wh::game {

namespace {

using renderer::gpu::Layer;

constexpr std::int32_t LAND = 0x180000;
constexpr std::int32_t WATER_BODY = 0x170000;
constexpr std::int32_t NEAR_WATER_BACK = 0x20001;
constexpr std::int32_t NEAR_WATER_FRONT = 0x20000;
constexpr std::int32_t HUD = 0x10;

}  // namespace

Layer layer_of(renderer::SortKey key) {
    const std::int32_t value = std::to_underlying(key);
    if (value > LAND) {
        return Layer::BACK;
    }

    if (value == LAND) {
        return Layer::LAND;
    }

    if (value == WATER_BODY || value == NEAR_WATER_BACK || value == NEAR_WATER_FRONT) {
        return Layer::WATER;
    }

    if (value > NEAR_WATER_BACK) {
        return Layer::OBJECT;
    }

    if (value > HUD) {
        return Layer::FRONT;
    }

    return Layer::HUD;
}

}  // namespace wh::game
