// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/land_follower.hh>

#include <bit>
#include <optional>
#include <span>
#include <variant>

namespace wh::renderer::match_view {

namespace {

// The target pictures' handles: the stop sign, then the short girders, then
// the long ones.
constexpr std::size_t TARGET_COUNT = 1 + (2 * renderer::GIRDER_COUNT);
constexpr int FOLD_TURN = 3;

const std::optional<assets::Image>& target_image(const renderer::PanelArt& panel, std::size_t handle) {
    if (handle == 0) {
        return panel.stop_sign;
    }

    if (handle <= renderer::GIRDER_COUNT) {
        return panel.short_girders.at(handle - 1);
    }

    return panel.long_girders.at(handle - 1 - renderer::GIRDER_COUNT);
}

std::optional<renderer::ImageView> view_of(const std::optional<assets::Image>& image) {
    return image ? std::optional(renderer::view_of(*image)) : std::nullopt;
}

}  // namespace

std::uint32_t art_checksum(const renderer::ImageView& art) {
    std::uint32_t sum = 0;

    if (art.height <= 0 || art.width <= 0) {
        return sum;
    }

    for (std::int32_t row = 0; row < art.height; ++row) {
        const auto bytes = art.pixels.subspan(static_cast<std::size_t>(row) * static_cast<std::size_t>(art.stride),
                                              static_cast<std::size_t>(art.width));
        std::uint32_t fold = 0;
        for (const std::uint8_t byte : bytes) {
            fold = byte + std::rotl(fold, FOLD_TURN);
        }

        sum += fold;
    }

    return sum;
}

LandFollower::LandFollower(const renderer::LandArt& land, const renderer::PanelArt& panel, const AimArrows& arrows,
                           const sim::MatchState& match)
    : panel_(&panel)
    , arrows_(&arrows)
    , land_(land, match) {
    static_cast<void>(land_.take_changes());
}

void LandFollower::on_event(const sim::MatchEvent& event) noexcept {
    land_.on_event(event);
    const auto* landed = std::get_if<sim::LandImaged>(&event);

    // A girder (its target picture) and an arrow (its aim-arrow picture); a
    // handle or sector past the art lands nothing.
    if (landed == nullptr || landed->index < 0) {
        return;
    }

    const auto index = static_cast<std::size_t>(landed->index);
    std::optional<renderer::ImageView> picture;

    if (landed->kind == sim::LandImageKind::GIRDER) {
        if (index < TARGET_COUNT) {
            picture = view_of(target_image(*panel_, index));
        }
    } else if (index < arrows_->size()) {
        picture = view_of(arrows_->at(index));
    }

    if (picture && !land_.land(*picture, landed->x, landed->y)) {
        ++refused_lands_;
    }
}

void LandFollower::after_step(const sim::MatchState& match) {
    land_.after_step(match);
    // Nothing redraws the edits.
    static_cast<void>(land_.take_changes());
}

}  // namespace wh::renderer::match_view
