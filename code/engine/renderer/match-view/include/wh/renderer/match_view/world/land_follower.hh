// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandFollower -- the land's art kept up with a match
// away from a frontend: LandView's craters, cuts and floods, and the pictures
// the match lands as landscape (a girder's target picture, an aim arrow) from
// the match's art. Below logic version 33 WA.exe's sync checksum adds that art
// to the collision mask's, so a played recording of such a match is checked
// with it.
#pragma once

#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/match_view/world/land_view.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::renderer::match_view {

// Whether the landscape's checksum hashes the art. The recoloured art it hashes
// when the teams recolour the land comes with the secondary (GfxC) archive,
// which wh::renderer::build_match_art refuses.
[[nodiscard]] constexpr bool checksum_hashes_art(std::int32_t logic_version) {
    return !sim::Rules{logic_version}.landscape_checksum_skips_art();
}

// The game's picture checksum on an 8-bit picture: each row's first `width`
// bytes folded (the fold turned left by 3, the byte added), the rows' folds
// summed.
[[nodiscard]] std::uint32_t art_checksum(const renderer::ImageView& art);

class LandFollower final : public sim::MatchObserver {
public:
    // The match's art (wh::renderer::build_match_art's land, panel and aim
    // arrows), which outlives the follower.
    using AimArrows = std::array<std::optional<assets::Image>, renderer::AIM_ARROW_COUNT>;
    LandFollower(const renderer::LandArt& land, const renderer::PanelArt& panel, const AimArrows& arrows,
                 const sim::MatchState& match);

    void on_event(const sim::MatchEvent& event) noexcept override;

    // After each step: the rows the water rose over.
    void after_step(const sim::MatchState& match);

    // The art's part of the sync checksum.
    [[nodiscard]] std::uint32_t checksum() const { return art_checksum(land_.art()); }

    // The pictures that did not land: their rows run past their bytes.
    [[nodiscard]] std::size_t refused_lands() const { return refused_lands_; }

private:
    const renderer::PanelArt* panel_;
    const AimArrows* arrows_;
    LandView land_;
    std::size_t refused_lands_ = 0;
};

}  // namespace wh::renderer::match_view
