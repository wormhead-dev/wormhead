// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/match_land.hh>

#include <resources/art_pictures.hh>

#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/match_view/world/land_art.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

namespace match_view = renderer::match_view;

// WA's restore queue holds this many changes; one more restores them all.
constexpr std::size_t MOST_WAITING = 256;

// The picture a girder (by its target picture's handle) or an arrow (by its
// sector) lands as; none past the art's.
std::optional<renderer::ImageView> landed_picture(const renderer::MatchArt& art, const sim::LandImaged& landed) {
    const auto index = static_cast<std::size_t>(landed.index);
    if (landed.kind == sim::LandImageKind::GIRDER) {
        return index < TARGET_PICTURE_COUNT
                   ? art_picture(art, art_picture_id(ArtPicture::FIRST_TARGET, static_cast<std::uint32_t>(index)))
                   : std::nullopt;
    }

    if (index < art.aim_arrows.size()) {
        if (const auto& arrow = art.aim_arrows.at(index)) {
            return renderer::view_of(*arrow);
        }
    }

    return std::nullopt;
}

}  // namespace

MatchLand::MatchLand(const renderer::MatchArt& art, const sim::MatchState& match, renderer::DisplayDriver& driver)
    : art_(art)
    , driver_(driver)
    , land_(art.land, match) {
    warn_once(driver_.build_landscape(art.land.land.art.width, art.land.land.art.height));
    // The land view's first change is the whole land.
    restore(land_.take_changes());
}

bool MatchLand::apply_event(const renderer::MatchArt& art, match_view::LandView& view, const sim::MatchEvent& event) {
    view.on_event(event);
    const auto* landed = std::get_if<sim::LandImaged>(&event);
    if (landed == nullptr || landed->index < 0) {
        return true;
    }

    const auto picture = landed_picture(art, *landed);
    return !picture || view.land(*picture, landed->x, landed->y).has_value();
}

void MatchLand::on_event(const sim::MatchEvent& event) {
    if (!apply_event(art_, land_, event) && !std::exchange(warned_, true)) {
        const auto* const landed = std::get_if<sim::LandImaged>(&event);
        spdlog::warn("a picture landed at {}, {} doesn't fit its rows: the land is left as it was", landed->x,
                     landed->y);
    }
}

void MatchLand::put_back(const match_view::LandSnapshot& snapshot) { land_.put_back(snapshot); }

void MatchLand::apply(const sim::MatchEvent& event) { static_cast<void>(apply_event(art_, land_, event)); }

void MatchLand::step(const sim::MatchState& match) { land_.after_step(match); }

void MatchLand::queue_changes() {
    for (const match_view::LandRect& change : land_.take_changes()) {
        if (waiting_.size() >= MOST_WAITING) {
            show_changes();
        }

        waiting_.push_back(change);
    }
}

void MatchLand::after_step(const sim::MatchState& match) {
    step(match);
    queue_changes();
}

void MatchLand::show_changes() { restore(std::exchange(waiting_, {})); }

void MatchLand::restore(std::span<const match_view::LandRect> changes) {
    for (const match_view::LandRect& change : changes) {
        warn_once(driver_.restore_landscape(
            {.left = change.left, .top = change.top, .right = change.right, .bottom = change.bottom}, land_.art()));
    }
}

void MatchLand::warn_once(const std::expected<void, renderer::RasterError>& done) {
    if (!done && !std::exchange(warned_, true)) {
        spdlog::warn("the display's landscape doesn't take the land (display error {})",
                     std::to_underlying(done.error()));
    }
}

}  // namespace wh::game
