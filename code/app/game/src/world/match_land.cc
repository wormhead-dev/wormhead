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
                     bool sky_shadows, bool sky_shadows_active)
    : art_(art)
    , driver_(driver)
    , land_(art.land, match)
    , sky_shadows_requested_(sky_shadows) {
    warn_once(driver_.build_landscape(art.land.land.art.width, art.land.land.art.height));
    if (sky_shadows_requested_) {
        const match_view::BitMask collision = land_.collision();
        map_width_ = collision.width;
        map_height_ = collision.height;
        shown_terrain_.assign(static_cast<std::size_t>(map_width_) * static_cast<std::size_t>(map_height_), 0);
        for (std::int32_t y = 0; y < map_height_; ++y) {
            for (std::int32_t x = 0; x < map_width_; ++x) {
                shown_terrain_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(map_width_)) +
                                  static_cast<std::size_t>(x)) = collision.at(x, y) ? 1 : 0;
            }
        }
    }

    // The land view's first change is the whole land; its collision is
    // already the displayed snapshot, so no patch copy is needed here.
    restore(land_.take_changes(), false);
    if (sky_shadows_requested_ && sky_shadows_active) {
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

    std::optional<renderer::ClipRect> dirty;
    for (const SkyPatch& patch : sky_pending_) {
        apply_patch(patch);
        const renderer::ClipRect area{
            .left = patch.area.left, .top = patch.area.top, .right = patch.area.right, .bottom = patch.area.bottom};
        if (!dirty) {
            dirty = area;
        } else {
            dirty->left = std::min(dirty->left, area.left);
            dirty->top = std::min(dirty->top, area.top);
            dirty->right = std::max(dirty->right, area.right);
            dirty->bottom = std::max(dirty->bottom, area.bottom);
        }
    }

    sky_pending_.clear();
    terrain_dirty_ = dirty;
    ++revision_;
}

void MatchLand::set_sky_shadows(bool enabled) {
    if (!sky_shadows_requested_ || enabled == sky_shadows_) {
        return;
    }

    if (enabled) {
        // The mask starts from the land the display currently shows; queued
        // restores still reach the display at their frame's end.
        sky_shadows_ = true;
        sky_pending_.clear();
        terrain_ = shown_terrain_;
        displayed_width_ = map_width_;
        displayed_height_ = map_height_;
        terrain_dirty_ = renderer::ClipRect{.left = 0, .top = 0, .right = map_width_, .bottom = map_height_};
        ++revision_;
    } else {
        sky_shadows_ = false;
        sky_pending_.clear();
        terrain_ = {};
        displayed_width_ = 0;
        displayed_height_ = 0;
        terrain_dirty_.reset();
    }
}

void MatchLand::restore(std::span<const match_view::LandRect> changes, bool capture_sky) {
    for (const match_view::LandRect& change : changes) {
        const renderer::ClipRect area{
            .left = change.left, .top = change.top, .right = change.right, .bottom = change.bottom};
        const bool track = capture_sky && sky_shadows_requested_;
        const std::optional<renderer::ClipRect> restored = track ? driver_.restored_landscape_area(area) : std::nullopt;
        warn_once(driver_.restore_landscape(area, land_.art()));
        if (restored) {
            capture_patch(*restored, land_.collision());
        }
    }
}

void MatchLand::capture_patch(const renderer::ClipRect& area, const match_view::BitMask& collision) {
    if (!sky_shadows_requested_) {
        return;
    }

    const std::int32_t left = std::clamp(area.left, 0, map_width_);
    const std::int32_t right = std::clamp(area.right, 0, map_width_);
    const std::int32_t top = std::clamp(area.top, 0, map_height_);
    const std::int32_t bottom = std::clamp(area.bottom, 0, map_height_);
    if (right <= left || bottom <= top) {
        return;
    }

    if (!sky_shadows_) {
        // While the SDL backend is inactive the displayed collision is still
        // tracked for a later switch, without building a frame patch.
        for (std::int32_t y = top; y < bottom; ++y) {
            for (std::int32_t x = left; x < right; ++x) {
                shown_terrain_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(map_width_)) +
                                  static_cast<std::size_t>(x)) = collision.at(x, y) ? 1 : 0;
            }
        }

        return;
    }

    SkyPatch patch{.area = {.left = left, .top = top, .right = right, .bottom = bottom}};
    patch.pixels.resize(static_cast<std::size_t>(right - left) * static_cast<std::size_t>(bottom - top));
    bool changed = false;
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            const std::uint8_t pixel = collision.at(x, y) ? 1 : 0;
            patch.pixels.at((static_cast<std::size_t>(y - top) * static_cast<std::size_t>(right - left)) +
                            static_cast<std::size_t>(x - left)) = pixel;
            changed =
                changed || shown_terrain_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(map_width_)) +
                                             static_cast<std::size_t>(x)) != pixel;
        }
    }

    // A restore that left every displayed collision byte unchanged needs no
    // waiting patch or terrain revision.
    if (!changed) {
        return;
    }

    // The display now shows this capture; a later restore of the same cell
    // replaces an earlier waiting snapshot and keeps its later place.
    apply_patch_to(shown_terrain_, map_width_, patch);
    std::erase_if(sky_pending_, [&](const SkyPatch& pending) {
        return pending.area.left == patch.area.left && pending.area.top == patch.area.top &&
               pending.area.right == patch.area.right && pending.area.bottom == patch.area.bottom;
    });
    sky_pending_.push_back(std::move(patch));
}

void MatchLand::apply_patch(const SkyPatch& patch) { apply_patch_to(terrain_, displayed_width_, patch); }

void MatchLand::apply_patch_to(std::vector<std::uint8_t>& destination, std::int32_t width, const SkyPatch& patch) {
    const std::int32_t patch_width = patch.area.right - patch.area.left;
    for (std::int32_t y = patch.area.top; y < patch.area.bottom; ++y) {
        for (std::int32_t x = patch.area.left; x < patch.area.right; ++x) {
            destination.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                           static_cast<std::size_t>(x)) =
                patch.pixels.at((static_cast<std::size_t>(y - patch.area.top) * static_cast<std::size_t>(patch_width)) +
                                static_cast<std::size_t>(x - patch.area.left));
        }
    }
}

MatchLand::Saved MatchLand::keep() const {
    return {.land = land_.keep(),
            .waiting = waiting_,
            .sky_pending = sky_pending_,
            .terrain = terrain_,
            .shown_terrain = shown_terrain_,
            .map_width = map_width_,
            .map_height = map_height_,
            .displayed_width = displayed_width_,
            .displayed_height = displayed_height_,
            .sky_shadows = sky_shadows_,
            .revision = revision_,
            .terrain_dirty = terrain_dirty_,
            .warned = warned_};
}

void MatchLand::put_back(const Saved& saved) {
    land_.put_back(saved.land);
    waiting_ = saved.waiting;
    sky_pending_ = saved.sky_pending;
    terrain_ = saved.terrain;
    shown_terrain_ = saved.shown_terrain;
    map_width_ = saved.map_width;
    map_height_ = saved.map_height;
    displayed_width_ = saved.displayed_width;
    displayed_height_ = saved.displayed_height;
    sky_shadows_ = saved.sky_shadows;
    revision_ = saved.revision;
    terrain_dirty_ = saved.terrain_dirty;
    warned_ = saved.warned;

    // The driver's landscape cells go back to the snapshot's art and masks.
    restore(land_.take_changes(), false);
    if (sky_shadows_) {
        // The next frame must send the restored terrain mask to a GPU that
        // last had the private copy's.
        terrain_dirty_ = renderer::ClipRect{.left = 0, .top = 0, .right = map_width_, .bottom = map_height_};
        ++revision_;
    }
}

void MatchLand::warn_once(const std::expected<void, renderer::RasterError>& done) {
    if (!done && !std::exchange(warned_, true)) {
        spdlog::warn("the display's landscape doesn't take the land (display error {})",
                     std::to_underlying(done.error()));
    }
}

}  // namespace wh::game
