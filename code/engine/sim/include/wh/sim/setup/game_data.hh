// SPDX-License-Identifier: GPL-3.0-or-later
// The game data the simulation reads, finished: how each sprite animates and
// the collision shapes, as the match's start builds them from
// the archives. Shape subtype 1, the landscape's own, is the setup's to add.
#pragma once

#include <wh/sim/state/match_setup.hh>

#include <array>
#include <optional>

namespace wh::sim::setup {

struct GameData {
    std::array<std::optional<GlyphTiming>, GLYPH_COUNT> glyphs{};
    std::array<std::optional<CollisionShape>, SHAPE_COUNT> shapes{};  // subtypes 2..41
    std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> landscape_cuts{};  // types 1..15
    ImageMasks target_images = ImageMasks(TARGET_IMAGE_COUNT);  // handles 0..18
    ImageMasks arrow_images = ImageMasks(ARROW_IMAGE_COUNT);    // arrow00.img..arrow31.img

    friend bool operator==(const GameData&, const GameData&) = default;
};

}  // namespace wh::sim::setup
