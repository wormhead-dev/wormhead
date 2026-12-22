// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/match_view/world/land_art.hh>
#include <wh/renderer/match_view/world/land_view.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::game {

// A match's land as the display shows it. The match's craters, cuts and
// landed girders change the land's art here; the display driver draws the
// land from cells of its own, which take each change after the frame it
// happened in, so it shows from the next frame, as in WA.
class MatchLand {
public:
    // The land of `match` as set up, all of it on `driver`'s landscape. The
    // art and the driver outlive it. With `sky_shadows` requested, the
    // displayed collision is tracked as the land changes, whether or not
    // `sky_shadows_active` exposes the mask on this backend now, so a later
    // switch to SDL starts from the displayed terrain.
    MatchLand(const renderer::MatchArt& art, const sim::MatchState& match, renderer::DisplayDriver& driver,
              bool sky_shadows = false, bool sky_shadows_active = true);

    // A crater, a cut, or a girder or an arrow landed.
    void on_event(const sim::MatchEvent& event);
    // The step's changes wait for the frame's end.
    void after_step(const sim::MatchState& match);
    // After a frame is drawn: the changes waiting reach the driver's landscape.
    void show_changes();
    // Before a frame is drawn: the sky's terrain mask takes the changes the
    // previous frame's restores made visible.
    void begin_frame();
    // Turns the sky's terrain mask on or off as the backend changes. Turning
    // it on takes the terrain the display currently shows, leaving queued
    // restores for their frame.
    void set_sky_shadows(bool enabled);

    // The land as the match has it now.
    [[nodiscard]] const renderer::match_view::LandView& view() const { return land_; }

    // The terrain mask the display's landscape actually shows this frame,
    // and a number that changes whenever that mask changes. It trails the
    // edited art by one frame, as the displayed land does, and is empty when
    // the match does not use sky shadows.
    [[nodiscard]] renderer::ImageView terrain() const {
        return {.width = displayed_width_, .height = displayed_height_, .stride = displayed_width_, .pixels = terrain_};
    }

    [[nodiscard]] std::uint64_t revision() const { return revision_; }

    // Whether the displayed collision is tracked for sky shadows, its size
    // and allocated capacity in bytes, and the restored cells waiting for
    // the next frame boundary. Empty and zero when sky shadows were not
    // requested.
    [[nodiscard]] std::size_t tracked_sky_bytes() const { return shown_terrain_.size(); }

    [[nodiscard]] std::size_t tracked_sky_capacity() const { return shown_terrain_.capacity(); }

    [[nodiscard]] std::size_t pending_sky_patches() const { return sky_pending_.size(); }

private:
    struct SkyPatch {
        renderer::match_view::LandRect area{};
        std::vector<std::uint8_t> pixels{};
    };

    void land_picture(const sim::LandImaged& landed);
    void restore(std::span<const renderer::match_view::LandRect> changes, bool capture_sky = true);
    void capture_patch(const renderer::ClipRect& area, const renderer::match_view::BitMask& collision);
    void apply_patch(const SkyPatch& patch);
    static void apply_patch_to(std::vector<std::uint8_t>& destination, std::int32_t width, const SkyPatch& patch);
    void warn_once(const std::expected<void, renderer::RasterError>& done);

    const renderer::MatchArt& art_;
    renderer::DisplayDriver& driver_;
    renderer::match_view::LandView land_;
    bool sky_shadows_requested_ = false;
    std::vector<renderer::match_view::LandRect> waiting_;
    std::vector<SkyPatch> sky_pending_;
    std::vector<std::uint8_t> terrain_;
    std::vector<std::uint8_t> shown_terrain_;
    std::int32_t map_width_ = 0;
    std::int32_t map_height_ = 0;
    std::int32_t displayed_width_ = 0;
    std::int32_t displayed_height_ = 0;
    bool sky_shadows_ = false;
    std::uint64_t revision_ = 0;
    bool warned_ = false;
};

}  // namespace wh::game
