// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <format>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;

constexpr std::int32_t OPAQUE = 0x10000;

}  // namespace

// The fuse's text as the mine writes it.
std::string mine_fuse_text(const MineScene& mine) {
    constexpr std::int32_t MS_A_SECOND = 1000;
    constexpr std::int32_t MS_A_FRAME = 20;
    constexpr std::int32_t HUNDREDTHS = 100;

    if (mine.dud) {
        return "Dud";
    }

    std::int32_t fuse = mine.fuse_ms;
    if (fuse < 0) {
        if (mine.registry_fuse) {
            fuse = *mine.registry_fuse;
        }

        if (fuse < 0) {
            return "?";
        }
    } else if (mine.launch_last >= 0 && mine.placed_mine_fuse >= 0 && !mine.set_off) {
        return std::format("{}", fuse / MS_A_SECOND);
    }

    // Whole frames, rounded up, in hundredths: ldiv then "%d.%02d".
    const std::int32_t left = math::wrapping_mul(wrapping_add(fuse, MS_A_FRAME - 1) / MS_A_FRAME, 2);
    return std::format("{}.{:02}", left / HUNDREDTHS, left % HUNDREDTHS);
}

// A mine's drawing: mineoff.spr (47), or mineon.spr (45) blinking four times a
// second while its fuse runs, turned by its angle ahead by the frame's fraction
// (upright once drowned); then, labelled and precise, its fuse 18 pixels above
// it.
std::expected<void, ObjectDrawError> draw_mine(const MineScene& mine, ObjectPictures& pictures,
                                               renderer::DrawList& list) {
    constexpr std::uint32_t OFF_SPRITE = std::to_underlying(ids::Sprite::MINEOFF);
    constexpr std::uint32_t ON_SPRITE = std::to_underlying(ids::Sprite::MINEON);
    constexpr std::int32_t QUARTERS = 4;
    constexpr std::int32_t MS_A_SECOND = 1000;
    constexpr std::int32_t IDLE_KEY = 0x120000;
    constexpr std::int32_t SET_OFF_KEY = 0xA0000;
    constexpr std::int32_t LABEL_KEY = 0xD0200;
    constexpr std::int32_t LABEL_LIFT = 0x120000;
    constexpr std::int32_t LABEL_SLOT = 7;
    std::int32_t angle = wrapping_add(
        mine.angle, static_cast<std::int32_t>((static_cast<std::int64_t>(mine.between_frames) * mine.spin) >>
                                              math::Fixed::WHOLE_SHIFT));
    const bool lit = mine.set_off && ((math::wrapping_mul(mine.fuse_ms, QUARTERS) / MS_A_SECOND) & 1) != 0;
    std::uint32_t sprite = lit ? ON_SPRITE : OFF_SPRITE;

    if (mine.drowned || mine.halve_impulse) {
        sprite = underwater_sprite(sprite);
    }

    if (mine.drowned) {
        angle = 0;
    }

    const std::int32_t doubled = math::wrapping_mul(mine.handle, 2);
    static_cast<void>(list.push(renderer::WorldSprite{
        .key = renderer::SortKey{wrapping_add(mine.set_off ? SET_OFF_KEY : IDLE_KEY, wrapping_add(doubled, 1))},
        .x = mine.x,
        .y = mine.y,
        .sprite = sprite,
        .phase = angle}));

    if (!labels_shown(mine.labels) || !mine.labels.precise) {
        return {};
    }

    const std::string text = mine_fuse_text(mine);
    const auto drawn = pictures.render(ObjectText::MINE_FUSE, {.text = text,
                                                               .slot = LABEL_SLOT,
                                                               .background = mine.labels.background,
                                                               .border = mine.labels.border,
                                                               .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(object_error(drawn.error()));
    }

    static_cast<void>(
        list.push(renderer::WorldImage{.key = renderer::SortKey{wrapping_add(doubled, LABEL_KEY)},
                                       .x = mine.x,
                                       .y = math::Fixed::from_raw(math::wrapping_sub(mine.y.raw(), LABEL_LIFT)),
                                       .image = drawn->image,
                                       .source_right = drawn->width,
                                       .source_bottom = drawn->height,
                                       .blit_flags = 0},
                  true));
    return {};
}

}  // namespace wh::renderer::match_view
