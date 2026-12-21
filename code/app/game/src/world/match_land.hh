// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/match_view/world/land_art.hh>
#include <wh/renderer/match_view/world/land_view.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>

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
    // art and the driver outlive it.
    MatchLand(const renderer::MatchArt& art, const sim::MatchState& match, renderer::DisplayDriver& driver);

    // A crater, a cut, or a girder or an arrow landed.
    void on_event(const sim::MatchEvent& event);
    // The step's changes wait for the frame's end.
    void after_step(const sim::MatchState& match);
    // After a frame is drawn: the changes waiting reach the driver's landscape.
    void show_changes();

    // The land as the match has it now, and a number that changes whenever
    // its art does.
    [[nodiscard]] const renderer::match_view::LandView& view() const { return land_; }

    [[nodiscard]] std::uint64_t revision() const { return revision_; }

private:
    void land_picture(const sim::LandImaged& landed);
    void restore(std::span<const renderer::match_view::LandRect> changes);
    void warn_once(const std::expected<void, renderer::RasterError>& done);

    const renderer::MatchArt& art_;
    renderer::DisplayDriver& driver_;
    renderer::match_view::LandView land_;
    std::vector<renderer::match_view::LandRect> waiting_;
    std::uint64_t revision_ = 1;
    bool warned_ = false;
};

}  // namespace wh::game
