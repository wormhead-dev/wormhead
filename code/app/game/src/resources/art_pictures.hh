// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/pictures/image.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>

#include <cstdint>
#include <optional>
#include <utility>

namespace wh::game {

// The cursor's target pictures: the stop sign, then the short girders and
// the long ones.
inline constexpr std::uint32_t TARGET_PICTURE_COUNT = 1 + (2 * renderer::GIRDER_COUNT);

// A team's two gravestones, in their numbers' order.
inline constexpr std::uint32_t GRAVES_PER_TEAM = 2;
inline constexpr std::uint32_t STANDING_GRAVE = 0;
inline constexpr std::uint32_t DROWNED_GRAVE = 1;

// The numbers a match's art is drawn by. The text pictures count up from 1,
// so the art's start far above them.
enum class ArtPicture : std::uint32_t {
    SKY = 0x80000000U,
    WIND_BAR,
    WEAPON_PANEL,
    // The Escape menu's two pictures.
    PAUSE_MENU,
    PAUSE_CONFIRMATION,
    // The chat panel's band.
    CHAT_BAND,
    // A flag per team, in the teams' order.
    FIRST_FLAG,
    // Two gravestones per team: standing, then drowned.
    FIRST_GRAVE = FIRST_FLAG + renderer::MAX_TEAMS,
    FIRST_TARGET = FIRST_GRAVE + (GRAVES_PER_TEAM * renderer::MAX_TEAMS),
    END = FIRST_TARGET + TARGET_PICTURE_COUNT,
};

// The number of `picture`, or of the one `offset` after it in its row.
[[nodiscard]] constexpr renderer::ImageId art_picture_id(ArtPicture picture, std::uint32_t offset = 0) {
    return renderer::ImageId{std::to_underlying(picture) + offset};
}

// The art's picture with number `image`: none for the wind bar, the weapon
// panel, the Escape menu and the chat band, which the match draws into and so
// aren't the art's, for a number that isn't the art's, and for a picture the art lacks.
[[nodiscard]] std::optional<renderer::ImageView> art_picture(const renderer::MatchArt& art, renderer::ImageId image);

}  // namespace wh::game
