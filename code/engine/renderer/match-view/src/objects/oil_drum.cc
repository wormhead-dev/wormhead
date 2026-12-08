// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/sprite_ids.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <algorithm>
#include <utility>

namespace wh::renderer::match_view {

// Oildrum1.spr (110) to oildrum4.spr by four times its push damage over the
// limit, turning with the frame count.
std::expected<void, ObjectDrawError> draw_oil_drum(const OilDrumScene& drum, renderer::DrawList& list) {
    constexpr std::int32_t FIRST_SPRITE = std::to_underlying(ids::Sprite::OILDRUM1);
    constexpr std::int32_t LAST_STEP = 3;
    constexpr std::int32_t STEPS = 4;
    constexpr std::int32_t FIRST_KEY = 0x100001;
    constexpr std::int32_t FRAMES_A_TURN = 50;
    constexpr std::int32_t WHOLE_SHIFT = 16;
    const auto step = math::divide(math::wrapping_mul(drum.push_damage, STEPS), drum.push_damage_limit);
    if (!step) {
        return std::unexpected(ObjectDrawError::DENT_DIVIDE_FAULT);
    }

    auto sprite = static_cast<std::uint32_t>(math::wrapping_add(std::min(*step, LAST_STEP), FIRST_SPRITE));

    if (drum.drowned) {
        sprite = underwater_sprite(sprite);
    }

    const auto turned = static_cast<std::int32_t>(static_cast<std::uint32_t>(drum.frame_count) << WHOLE_SHIFT);
    static_cast<void>(
        list.push(renderer::WorldSprite{.key = renderer::SortKey{math::wrapping_add(drum.handle, FIRST_KEY)},
                                        .x = drum.x,
                                        .y = drum.y,
                                        .sprite = sprite,
                                        .phase = turned / FRAMES_A_TURN}));
    return {};
}

}  // namespace wh::renderer::match_view
