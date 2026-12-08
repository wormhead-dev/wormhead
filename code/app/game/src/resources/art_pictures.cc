// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/art_pictures.hh>

#include <wh/assets/pictures/image.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

namespace wh::game {

namespace {

// A picture the art may lack.
std::optional<renderer::ImageView> view_if_there(const std::optional<assets::Image>& image) {
    return image ? std::optional(renderer::view_of(*image)) : std::nullopt;
}

std::optional<renderer::ImageView> target_picture(const renderer::PanelArt& panel, std::uint32_t target) {
    if (target == 0) {
        return view_if_there(panel.stop_sign);
    }

    const std::size_t girder = target - 1;
    return girder < renderer::GIRDER_COUNT ? view_if_there(panel.short_girders.at(girder))
                                           : view_if_there(panel.long_girders.at(girder - renderer::GIRDER_COUNT));
}

std::optional<renderer::ImageView> grave_picture(const renderer::MatchArt& art, std::uint32_t grave) {
    const auto& pair = art.graves.at(grave / GRAVES_PER_TEAM);
    if (!pair) {
        return std::nullopt;
    }

    return renderer::view_of(grave % GRAVES_PER_TEAM == STANDING_GRAVE ? pair->standing : pair->drowned);
}

}  // namespace

std::optional<renderer::ImageView> art_picture(const renderer::MatchArt& art, renderer::ImageId image) {
    const auto number = std::to_underlying(image);
    if (number >= std::to_underlying(ArtPicture::END) || number < std::to_underlying(ArtPicture::FIRST_FLAG)) {
        return image == art_picture_id(ArtPicture::SKY) ? view_if_there(art.sky.picture) : std::nullopt;
    }

    if (number >= std::to_underlying(ArtPicture::FIRST_TARGET)) {
        return target_picture(art.panel, number - std::to_underlying(ArtPicture::FIRST_TARGET));
    }

    if (number >= std::to_underlying(ArtPicture::FIRST_GRAVE)) {
        return grave_picture(art, number - std::to_underlying(ArtPicture::FIRST_GRAVE));
    }

    return view_if_there(art.flags.at(number - std::to_underlying(ArtPicture::FIRST_FLAG)));
}

}  // namespace wh::game
