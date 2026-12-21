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

#include <algorithm>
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

MatchLand::MatchLand(const renderer::MatchArt& art, const sim::MatchState& match, renderer::DisplayDriver& driver,
                     bool sky_shadows)
    : art_(art)
    , driver_(driver)
    , land_(art.land, match) {
    warn_once(driver_.build_landscape(art.land.land.art.width, art.land.land.art.height));
    // The land view's first change is the whole land.
    restore(land_.take_changes());
    if (sky_shadows) {
        set_sky_shadows(true);
    }
}

void MatchLand::on_event(const sim::MatchEvent& event) {
    land_.on_event(event);
    if (const auto* landed = std::get_if<sim::LandImaged>(&event)) {
        land_picture(*landed);
    }
}

void MatchLand::land_picture(const sim::LandImaged& landed) {
    if (landed.index < 0) {
        return;
    }

    const auto picture = landed_picture(art_, landed);
    if (!picture) {
        return;
    }

    if (!land_.land(*picture, landed.x, landed.y)) {
        if (!std::exchange(warned_, true)) {
            spdlog::warn("a picture landed at {}, {} doesn't fit its rows: the land is left as it was", landed.x,
                         landed.y);
        }
    }
}

void MatchLand::after_step(const sim::MatchState& match) {
    land_.after_step(match);
    for (const match_view::LandRect& change : land_.take_changes()) {
        if (waiting_.size() >= MOST_WAITING) {
            show_changes();
        }

        waiting_.push_back(change);
    }
}

void MatchLand::show_changes() {
    const std::vector<match_view::LandRect> changes = std::exchange(waiting_, {});
    if (changes.empty()) {
        return;
    }

    restore(changes);
}

void MatchLand::begin_frame() {
    if (!sky_shadows_ || sky_pending_.empty()) {
        return;
    }

    for (const SkyPatch& patch : sky_pending_) {
        apply_patch(patch);
    }

    sky_pending_.clear();
    ++revision_;
}

void MatchLand::set_sky_shadows(bool enabled) {
    if (enabled == sky_shadows_) {
        return;
    }

    if (enabled) {
        // Flush queued restores first so the collision mask matches the
        // displayed landscape, then take a whole-map snapshot of it.
        if (!waiting_.empty()) {
            show_changes();
        }

        sky_shadows_ = true;
        sky_pending_.clear();
        rebuild_sky_terrain();
        ++revision_;
    } else {
        sky_shadows_ = false;
        sky_pending_.clear();
        terrain_.clear();
        displayed_width_ = 0;
        displayed_height_ = 0;
    }
}

void MatchLand::rebuild_sky_terrain() {
    const match_view::BitMask collision = land_.collision();
    displayed_width_ = collision.width;
    displayed_height_ = collision.height;
    terrain_.assign(static_cast<std::size_t>(displayed_width_) * static_cast<std::size_t>(displayed_height_), 0);
    for (std::int32_t y = 0; y < displayed_height_; ++y) {
        for (std::int32_t x = 0; x < displayed_width_; ++x) {
            terrain_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(displayed_width_)) +
                        static_cast<std::size_t>(x)) = collision.at(x, y) ? 1 : 0;
        }
    }
}

void MatchLand::restore(std::span<const match_view::LandRect> changes) {
    for (const match_view::LandRect& change : changes) {
        const renderer::ClipRect area{
            .left = change.left, .top = change.top, .right = change.right, .bottom = change.bottom};
        const std::optional<renderer::ClipRect> restored =
            sky_shadows_ ? driver_.restored_landscape_area(area) : std::nullopt;
        warn_once(driver_.restore_landscape(area, land_.art()));
        if (restored) {
            capture_patch(*restored, land_.collision());
        }
    }
}

void MatchLand::capture_patch(const renderer::ClipRect& area, const match_view::BitMask& collision) {
    const std::int32_t left = std::clamp(area.left, 0, displayed_width_);
    const std::int32_t right = std::clamp(area.right, 0, displayed_width_);
    const std::int32_t top = std::clamp(area.top, 0, displayed_height_);
    const std::int32_t bottom = std::clamp(area.bottom, 0, displayed_height_);
    if (right <= left || bottom <= top) {
        return;
    }

    SkyPatch patch{.area = {.left = left, .top = top, .right = right, .bottom = bottom}};
    patch.pixels.resize(static_cast<std::size_t>(right - left) * static_cast<std::size_t>(bottom - top));
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            patch.pixels.at((static_cast<std::size_t>(y - top) * static_cast<std::size_t>(right - left)) +
                            static_cast<std::size_t>(x - left)) = collision.at(x, y) ? 1 : 0;
        }
    }

    // A restore queue may refresh the same cell many times at once; one
    // captured patch of it is enough.
    const bool duplicate = std::ranges::any_of(sky_pending_, [&](const SkyPatch& pending) {
        return pending.area.left == patch.area.left && pending.area.top == patch.area.top &&
               pending.area.right == patch.area.right && pending.area.bottom == patch.area.bottom;
    });
    if (!duplicate) {
        sky_pending_.push_back(std::move(patch));
    }
}

void MatchLand::apply_patch(const SkyPatch& patch) {
    const std::int32_t width = patch.area.right - patch.area.left;
    for (std::int32_t y = patch.area.top; y < patch.area.bottom; ++y) {
        for (std::int32_t x = patch.area.left; x < patch.area.right; ++x) {
            terrain_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(displayed_width_)) +
                        static_cast<std::size_t>(x)) =
                patch.pixels.at((static_cast<std::size_t>(y - patch.area.top) * static_cast<std::size_t>(width)) +
                                static_cast<std::size_t>(x - patch.area.left));
        }
    }
}

void MatchLand::warn_once(const std::expected<void, renderer::RasterError>& done) {
    if (!done && !std::exchange(warned_, true)) {
        spdlog::warn("the display's landscape doesn't take the land (display error {})",
                     std::to_underlying(done.error()));
    }
}

}  // namespace wh::game
