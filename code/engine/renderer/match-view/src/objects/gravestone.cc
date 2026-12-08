// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/sprite_ids.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <utility>

namespace wh::renderer::match_view {

// A gravestone's message RENDER: the team's gravestone sprite, from grave1.spr for
// its first, flipped by its spin and underwater once it has drowned; or the
// team's own picture, 12 pixels up.
void draw_gravestone(const GravestoneScene& grave, renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0x140000;
    // Team sprite 1 is grave1.spr.
    constexpr std::int32_t SPRITE_OFFSET = std::to_underlying(ids::Sprite::GRAVE1) - 1;
    constexpr std::uint32_t FLIPPED = 0x40000;
    constexpr std::int32_t PICTURE_LIFT = 0xC0000;
    constexpr std::uint32_t PICTURE_FLAGS = 1;
    const renderer::SortKey key{math::wrapping_add(grave.handle, FIRST_KEY)};

    if (grave.team_sprite != 0) {
        auto sprite = static_cast<std::uint32_t>(math::wrapping_add(grave.team_sprite, SPRITE_OFFSET));

        if (grave.spin > 0) {
            sprite ^= FLIPPED;
        }

        if (grave.has_drowned) {
            sprite = underwater_sprite(sprite);
        }

        static_cast<void>(list.push(renderer::WorldSprite{
            .key = key, .x = grave.x, .y = grave.y, .sprite = sprite, .phase = grave.sprite_spin}));
        return;
    }

    const GravePicture& picture = grave.pictures.at(grave.has_drowned ? 1 : 0);
    static_cast<void>(
        list.push(renderer::WorldImage{.key = key,
                                       .x = grave.x,
                                       .y = math::Fixed::from_raw(math::wrapping_sub(grave.y.raw(), PICTURE_LIFT)),
                                       .image = picture.image,
                                       .source_right = picture.width,
                                       .source_bottom = picture.height,
                                       .blit_flags = PICTURE_FLAGS}));
}

}  // namespace wh::renderer::match_view
