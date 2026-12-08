// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sim/state/decor.hh>

#include <cstdint>
#include <span>
#include <vector>

namespace wh::game {

// The menu's clouds: WA's landscape decor (sim::scatter_decor), scattered
// over a map at the stock height as wide as the picture and 128 px more
// past each side, and stepped as the decor's handler steps it
// (sim::step_decor), with no wind. A cloud comes back 128 px past the map's
// sides, 256 px off the picture.
class MenuClouds {
public:
    // The clouds over a picture `width` pixels wide.
    explicit MenuClouds(std::int32_t width);

    // A step: each cloud animates and drifts.
    void step();

    // The map is as wide as a picture `width` pixels wide from now on; the
    // clouds stay where they are.
    void resize(std::int32_t width);

    // The clouds, farthest first.
    [[nodiscard]] std::span<const sim::DecorBlock> blocks() const { return blocks_; }

    // The sprites they're drawn with, each once.
    [[nodiscard]] std::vector<std::uint16_t> sprites() const;

    // Where the clouds' band starts, in world pixels: the first cloud's place
    // down.
    [[nodiscard]] std::int32_t band_top() const;

private:
    std::vector<sim::DecorBlock> blocks_;
    std::int32_t width_;
};

}  // namespace wh::game
