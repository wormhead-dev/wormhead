// SPDX-License-Identifier: GPL-3.0-or-later
// The cursor's target images as the girders use them: stopsign.img, then
// grds0.img to grds8.img and grdl0.img to grdl8.img, the short and long
// girder at nine angles. The simulation keeps where each picture is not 0;
// its colours are drawing. The pictures come from the primary Gfx archive;
// reading them is the caller's.
#pragma once

#include <wh/sim/setup/collision_shapes.hh>
#include <wh/sim/state/match_setup.hh>

#include <array>
#include <cstdint>

namespace wh::sim::setup {

inline constexpr std::size_t GIRDER_ANGLES = 9;

struct TargetSources {
    ShapePicture stop_sign;                               // stopsign.img
    std::array<ShapePicture, GIRDER_ANGLES> short_girders;  // grds0.img..grds8.img
    std::array<ShapePicture, GIRDER_ANGLES> long_girders;   // grdl0.img..grdl8.img
};

// The images by the cursor's handle: 0 the stop sign, 1..9 the short
// girders, 10..18 the long ones. From logic version 44 the level short
// girder (grds4, handle 5) is its own top-left 70 x 20 pixels.
[[nodiscard]] ImageMasks build_target_images(const TargetSources& sources, std::int32_t logic_version);

// The aim-arrow pictures whole, which a Longbow arrow lands as landscape;
// the collision shapes are their centred crops.
[[nodiscard]] ImageMasks build_arrow_images(const std::array<ShapePicture, AIM_ARROW_COUNT>& arrows);

}  // namespace wh::sim::setup
