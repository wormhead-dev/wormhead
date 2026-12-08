// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's 64 flying landscape pixels (registry key (0, 19)):
// weapons knock them out of the land (message SPAWN_DEBRIS), gravity carries them
// (message PRESENTATION), and each frame draws them as outlined dots (type 0xB) in the
// land's colour (message RENDER). A pixel goes once it is below the water or flies
// into land from outside it; the frame's draw checks that too, at the place it
// draws.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

// One pixel (0x18 bytes).
struct DebrisPixel {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t colour = 0;     // the land's colour where it came from
    std::int32_t inside_land = 0;  // the last probe of its place

    friend constexpr bool operator==(const DebrisPixel&, const DebrisPixel&) = default;
};

// The landscape's solidity at a whole pixel, as the landscape answers it.
class LandProbe {
public:
    virtual ~LandProbe() = default;
    [[nodiscard]] virtual std::int32_t solid_at(std::int32_t x, std::int32_t y) const = 0;

protected:
    LandProbe() = default;
    LandProbe(const LandProbe&) = default;
    LandProbe(LandProbe&&) = default;
    LandProbe& operator=(const LandProbe&) = default;
    LandProbe& operator=(LandProbe&&) = default;
};

class DebrisPool {
public:
    static constexpr std::size_t CAPACITY = 64;

    // Message SPAWN_DEBRIS: while fewer than 64 fly; its place probed at once. False
    // when full.
    bool add(math::Fixed x, math::Fixed y, math::Fixed speed_x, math::Fixed speed_y, std::int32_t colour,
             const LandProbe& land);
    // A pixel put back as the game's pool holds it, its last probe kept.
    // False when full.
    bool restore(const DebrisPixel& pixel);
    // Message PRESENTATION.
    void tick(math::Fixed gravity, std::int32_t water_line, const LandProbe& land);
    // Message RENDER, which also removes the pixels its probe finds gone.
    void draw(std::int32_t between_steps, std::int32_t water_line, const LandProbe& land, renderer::DrawList& list);

    [[nodiscard]] std::span<const DebrisPixel> pixels() const { return std::span(pixels_).first(count_); }

private:
    void remove(std::size_t index);

    std::array<DebrisPixel, CAPACITY> pixels_{};
    std::size_t count_ = 0;
};

}  // namespace wh::renderer::match_view
