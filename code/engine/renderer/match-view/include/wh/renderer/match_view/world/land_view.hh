// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandView -- the land's art as the view keeps it
// (the landscape's drawing half): land.dat's art, its collision and display
// masks, and the soil from the art builder (wh::renderer::load_land_art). The
// match's explosions carve it: ExplosionEffects' crater, and every row the
// water's rise covers floods. Each edit leaves a rectangle for the frontend to
// restore into the display's landscape cells (the landscape's restore queue,
// then the driver's region restore). The collision mask here is the drawing's
// own copy: the match keeps its own.
#pragma once

#include <wh/renderer/art/land_art.hh>
#include <wh/renderer/match_view/world/land_art.hh>
#include <wh/renderer/match_view/world/land_shapes.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <expected>
#include <vector>

namespace wh::renderer::match_view {

// The land as the turn's snapshot found it: what the landscape's undo puts back
// for the instant replay, the art and both masks of each rectangle edited
// since. The view keeps all of it, which comes to the same land while the undo
// is not full (a full undo plays no replay), and the water level it last
// flooded to.
struct LandSnapshot {
    std::vector<std::uint8_t> art{};
    std::vector<std::uint8_t> collision{};
    std::vector<std::uint8_t> display{};
    std::int32_t water_level = 0;

    friend bool operator==(const LandSnapshot&, const LandSnapshot&) = default;
};

class LandView {
public:
    // The art builder's land for `match` as set up: its clip, whether it is
    // indestructible, its water level and the crater's rules, and its border
    // painted as the match's setup paints it. The first change is the whole
    // land (the driver's region save restores all of it).
    LandView(const renderer::LandArt& land, const sim::MatchState& match);

    // ExplosionEffects carves its crater, LandCut cuts its shape, and
    // ZoneCut clears the land outside its span; every other event leaves the
    // land (LandImaged's pictures are the frontend's,
    // which lands them with land()).
    void on_event(const sim::MatchEvent& event);

    // After each step: the rows the water rose over, one at a time.
    void after_step(const sim::MatchState& match);

    // A cut: the cut shape of `type` lands with its hotspot on (x, y): a fire's
    // scorch, the Blow Torch, the Fire Punch. Nothing for a shape the game data
    // did not give.
    void cut(std::size_t type, std::int32_t x, std::int32_t y);

    // A picture lands as landscape centred on (x, y): a girder's (its target
    // picture), a Longbow arrow's (its aim-arrow picture). The view keeps no
    // recoloured art. A picture whose rows run past its bytes is refused, and
    // changes nothing.
    [[nodiscard]] std::expected<void, renderer::BlitFault> land(const renderer::ImageView& image, std::int32_t x,
                                                                std::int32_t y);

    // The land as it is now, for the instant replay to put back.
    [[nodiscard]] LandSnapshot keep() const;
    // The instant replay's reload: the land as `snapshot` kept it, all of it
    // to restore.
    void put_back(const LandSnapshot& snapshot);

    // The rectangles edited since the last call, in order.
    [[nodiscard]] std::vector<LandRect> take_changes();

    // The art as the display's landscape cells copy it.
    [[nodiscard]] renderer::ImageView art() const { return art_.view(); }

    // The drawing's copies of the masks, collision and display.
    [[nodiscard]] BitMask collision() const;
    [[nodiscard]] BitMask display() const;

    LandView(const LandView&) = delete;
    LandView& operator=(const LandView&) = delete;
    LandView(LandView&&) = delete;
    LandView& operator=(LandView&&) = delete;
    ~LandView() = default;

private:
    [[nodiscard]] LandArt edit();

    renderer::IndexedSurface art_;
    std::int32_t mask_stride_ = 0;
    std::vector<std::uint8_t> collision_;
    std::vector<std::uint8_t> display_;
    std::vector<std::uint8_t> soil_;
    std::int32_t rim_ = 0;
    std::int32_t layer_rim_ = 0;
    std::int32_t clip_left_ = 0;
    std::int32_t clip_top_ = 0;
    std::int32_t clip_right_ = 0;
    std::int32_t clip_bottom_ = 0;
    bool frozen_ = false;
    CraterRules rules_{};
    CraterStencils stencils_;
    LandShapes shapes_;
    std::int32_t water_level_ = 0;
    std::vector<LandRect> changes_;
};

}  // namespace wh::renderer::match_view
