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
constexpr std::int32_t HUD = 0x10;

}  // namespace

Layer layer_of(renderer::SortKey key, bool readable) {
    const std::int32_t value = std::to_underlying(key);
    // The waves behind the land (rows 1 and 2) and the band of water behind
    // it draw above the landscape's key: they are water for the effects and
    // still take the drop shadow as background. The back sprite's row is the
    // theme's scenery, not water.
    constexpr std::int32_t BACK_WAVE_1 = 0x1A0001;
    constexpr std::int32_t BACK_WAVE_2 = 0x1A0002;
    constexpr std::int32_t WATER_BAND = 0x1A0004;
    constexpr std::int32_t FRONT_WAVES_FIRST = 0x1FFFE;  // rows -2 and -1, then row 0
    constexpr std::int32_t FRONT_WAVES_LAST = 0x20000;

    if (value > LAND) {
        if (value == BACK_WAVE_1 || value == BACK_WAVE_2 || value == WATER_BAND) {
            return Layer::WATER_SHADOW;
        }

        return Layer::BACK;
    }

    if (value == LAND) {
        return Layer::LAND;
    }

    if (value == WATER_BODY || value == NEAR_WATER_BACK || (value >= FRONT_WAVES_FIRST && value <= FRONT_WAVES_LAST)) {
        return Layer::WATER;
    }

    if (value > NEAR_WATER_BACK) {
        // Only a readable draw that already drew in the object layer changes
        // layer; a readable draw in front of the water or in the HUD was not
        // a caster before and must not become one.
        return readable ? Layer::READABLE : Layer::OBJECT;
    }

    if (value > HUD) {
        return Layer::FRONT;
    }

    return Layer::HUD;
}

}  // namespace wh::game
