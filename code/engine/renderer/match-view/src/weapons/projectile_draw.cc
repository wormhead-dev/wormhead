// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/weapons/projectile_draw.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/object_view.hh>

#include <algorithm>
#include <format>
#include <string>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::uint32_t MIRRORED = 0x40000;
constexpr std::int32_t FULL_PHASE = 0xFFFF;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::int32_t shifted(std::int32_t value) { return Fixed::from_int(value).raw(); }

ProjectileDrawError text_error(TextImageError error) {
    return error == TextImageError::FONT_SLOT_OUT_OF_TABLE ? ProjectileDrawError::TEXT_FONT_OUT_OF_TABLE
                                                           : ProjectileDrawError::TEXT_NO_FONT;
}

std::uint32_t sprite_of(std::int32_t sprite) { return static_cast<std::uint32_t>(sprite); }

}  // namespace

std::string projectile_fuse_text(std::int32_t fuse_left_ms, bool precise) {
    constexpr std::int32_t MS_A_SECOND = 1000;
    constexpr std::int32_t MS_A_HUNDREDTH = 10;

    if (precise) {
        return std::format("{}.{:02}", fuse_left_ms / MS_A_SECOND, (fuse_left_ms % MS_A_SECOND) / MS_A_HUNDREDTH);
    }

    return std::format("{}", wrapping_add(fuse_left_ms, MS_A_SECOND - 1) / MS_A_SECOND);
}

std::expected<void, ProjectileDrawError> draw_projectile(const ProjectileScene& shot, ProjectileLook& look,
                                                         ProjectilePictures& pictures, renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0x50000;
    constexpr std::int32_t FUSE_LIFT = 0x120000;
    constexpr std::int32_t CALM_FUSE_MS = 3000;
    constexpr std::int32_t WARNING_SLOT = 6;
    constexpr std::int32_t BLINK_FRAMES = 25;
    constexpr std::int32_t FRAMES_A_TURN = 50;
    constexpr std::int32_t WALK_FRAMES = 5;
    constexpr std::int32_t DIG_FRAMES = 3;
    constexpr std::int32_t WIDEST_ROLL = 3;
    const ShotLook& shown = shot.homing_started ? shot.homing_look : shot.look;
    const std::int32_t key = wrapping_add(wrapping_mul(shot.handle, 2), FIRST_KEY);
    const renderer::SortKey sprite_key{wrapping_add(key, 1)};
    const auto frame = static_cast<std::int32_t>(shot.frame);
    std::int32_t y = shot.y.raw();

    if (shot.fuse_left_ms != 0 && (shot.fuse_labels || shot.fuse_left_ms < shot.fuse_shown_ms) && !shot.drowned) {
        TextRequest request{
            .text = {}, .slot = WARNING_SLOT, .background = shot.background, .border = shot.border, .alpha = OPAQUE};

        if (shot.fuse_left_ms < CALM_FUSE_MS) {
            request.slot = 0;
            request.border = ((shot.frame_count / BLINK_FRAMES) & 1) != 0 ? shot.highlight : shot.border;
        }

        const std::string text = projectile_fuse_text(shot.fuse_left_ms, shot.fuse_labels);
        request.text = text;
        const auto drawn = pictures.render(ProjectileText::FUSE, request);
        if (!drawn) {
            return std::unexpected(text_error(drawn.error()));
        }

        static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{key},
                                                         .x = Fixed::from_raw(wrapping_sub(shot.x.raw(), FUSE_LIFT)),
                                                         .y = Fixed::from_raw(wrapping_sub(y, FUSE_LIFT)),
                                                         .image = drawn->image,
                                                         .source_right = drawn->width,
                                                         .source_bottom = drawn->height,
                                                         .blit_flags = 0},
                                    true));
    }

    if (shot.flight == sim::Flight::WALKING) {
        if (shot.drowned) {
            std::uint32_t sprite = underwater_sprite(sprite_of(shown.sprite));

            if (shot.direction < 0) {
                sprite |= MIRRORED;
            }

            static_cast<void>(list.push(renderer::WorldSprite{.key = sprite_key,
                                                              .x = shot.x,
                                                              .y = shot.y,
                                                              .sprite = sprite,
                                                              .phase = shifted(frame) / FRAMES_A_TURN}));
            return {};
        }

        if (shot.walk_phase == sim::WalkPhase::FLYING) {
            look.phase = shot.heading;
            std::uint32_t sprite = sprite_of(shot.walk_sprites.at(((frame / WALK_FRAMES) & 1) != 0 ? 0 : 1));

            if ((y >> Fixed::WHOLE_SHIFT) >= shot.water_level) {
                sprite = underwater_sprite(sprite);
            }

            static_cast<void>(list.push(renderer::WorldSprite{
                .key = sprite_key, .x = shot.x, .y = shot.y, .sprite = sprite, .phase = shot.heading}));
            return {};
        }

        y = wrapping_add(y, shifted(shot.walk_lift));
    }

    std::int32_t sprite = shot.alternate ? shot.alternate_sprite : shown.sprite;
    std::int32_t direction = shot.direction;

    switch (shown.spin) {
    case ShotSpin::FUSE: {
        const auto burnt = math::divide(static_cast<std::int64_t>(shifted(shot.fuse_left_ms)), shot.fuse_ms);
        if (!burnt) {
            return std::unexpected(ProjectileDrawError::FUSE_DIVIDE_FAULT);
        }

        const std::int32_t turned = wrapping_sub(Fixed::ONE_RAW, *burnt);
        look.phase = turned < 0 ? 0 : std::min(turned, FULL_PHASE);
        break;
    }
    case ShotSpin::ENTITY:
        look.phase = shot.angle;

        if (shot.targetable && !shot.settle_hold) {
            look.phase = wrapping_add(scaled(shot.spin, shot.between_frames), shot.angle);
        }

        break;
    case ShotSpin::HEADING:
        if (shot.speed_x.raw() != 0 || shot.speed_y.raw() != 0) {
            look.phase = math::atan2(shot.speed_x, Fixed::from_raw(math::wrapping_neg(shot.speed_y.raw()))).units;
        }

        break;
    case ShotSpin::ROLL: {
        direction = shot.speed_x.raw() >= 0 ? 1 : -1;
        const std::int32_t rolled =
            std::min((math::wrapping_abs(shot.speed_x.raw()) / 2) >> Fixed::WHOLE_SHIFT, WIDEST_ROLL);
        sprite = wrapping_add(sprite, rolled);
        break;
    }
    default:
        break;
    }

    std::int32_t phase = look.phase;

    if (shot.flight == sim::Flight::BURROWING) {
        if (!shot.digging) {
            sprite = shot.dig_sprites.at(0);
        } else {
            // A negative frame count's remainder keeps the sprite as it is.
            const std::int32_t step = (frame / DIG_FRAMES) % DIG_FRAMES;
            if (step >= 0) {
                sprite = shot.dig_sprites.at(static_cast<std::size_t>(step) + 1);
            }
        }

        look.phase = wrapping_mul(math::atan2(Fixed::from_raw(math::wrapping_abs(shot.speed_x.raw())),
                                              Fixed::from_raw(math::wrapping_neg(shot.speed_y.raw())))
                                      .units,
                                  2);
        phase = std::clamp(look.phase, 0, FULL_PHASE);
    }

    std::uint32_t drawn = sprite_of(sprite);

    if (shot.drowned || shot.halve_impulse) {
        phase = 0;
        drawn = underwater_sprite(drawn);
    }

    if (direction < 0) {
        drawn |= MIRRORED;
    }

    static_cast<void>(list.push(renderer::WorldSprite{
        .key = sprite_key, .x = shot.x, .y = Fixed::from_raw(y), .sprite = drawn, .phase = phase}));
    return {};
}

std::expected<void, ProjectileDrawError> draw_projectile_pointer(const ProjectilePointerScene& shot,
                                                                 ProjectilePictures& pictures,
                                                                 renderer::DrawList& list) {
    constexpr std::int32_t INSET = 0x300000;  // 48 px
    constexpr std::int32_t MARKER_KEY = 0x50001;
    constexpr std::int32_t DISTANCE_KEY = 0xD0000;
    constexpr std::int32_t KEY_SPACING = 4;
    constexpr std::int32_t TEAM_MARKERS = 32;
    constexpr std::int32_t FACING_BACK = 0x8000;
    constexpr std::int32_t DISTANCE_BACK = 5;  // 32 px
    constexpr std::int32_t TENS = 10;
    constexpr std::int32_t DISTANCE_SLOT = 6;
    const std::int32_t x = shot.x.raw();
    const std::int32_t y = shot.y.raw();
    if (x >= shot.map_left.raw() && x <= shot.map_right.raw() && y >= shot.map_top.raw()) {
        return {};
    }

    const std::int32_t edge_x =
        std::min(std::max(x, wrapping_add(shot.map_left.raw(), INSET)), wrapping_sub(shot.map_right.raw(), INSET));
    const std::int32_t edge_y = std::max(y, wrapping_add(shot.map_top.raw(), INSET));
    std::int32_t facing = 0;

    if (shot.speed_x.raw() != 0 || shot.speed_y.raw() != 0) {
        facing = FACING_BACK - math::atan2(shot.speed_x, Fixed::from_raw(math::wrapping_neg(shot.speed_y.raw()))).units;
    }

    const std::int32_t base_key = wrapping_mul(KEY_SPACING, shot.handle);

    if (shot.team != 0) {
        static_cast<void>(
            list.push(renderer::WorldSprite{.key = renderer::SortKey{wrapping_add(base_key, MARKER_KEY)},
                                            .x = Fixed::from_raw(edge_x),
                                            .y = Fixed::from_raw(edge_y),
                                            .sprite = sprite_of(wrapping_add(shot.team_marker, TEAM_MARKERS)),
                                            .phase = facing},
                      true));
    }

    Fixed away_x = Fixed::from_raw(wrapping_sub(x, edge_x));
    Fixed away_y = Fixed::from_raw(wrapping_sub(y, edge_y));
    const Fixed distance = math::normalize(away_x, away_y, shot.logic_version);
    const std::string text = std::format("{}", distance.whole() / TENS);
    const auto drawn = pictures.render(
        ProjectileText::DISTANCE,
        {.text = text, .slot = DISTANCE_SLOT, .background = shot.background, .border = shot.border, .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(text_error(drawn.error()));
    }

    Fixed way_x = shot.speed_x;
    Fixed way_y = shot.speed_y;
    static_cast<void>(math::normalize(way_x, way_y, shot.logic_version));
    const auto back = [](std::int32_t edge, Fixed unit) {
        return Fixed::from_raw(
            wrapping_sub(edge, static_cast<std::int32_t>(static_cast<std::uint32_t>(unit.raw()) << DISTANCE_BACK)));
    };
    static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{wrapping_add(base_key, DISTANCE_KEY)},
                                                     .x = back(edge_x, way_x),
                                                     .y = back(edge_y, way_y),
                                                     .image = drawn->image,
                                                     .source_right = drawn->width,
                                                     .source_bottom = drawn->height,
                                                     .blit_flags = 0},
                                true));
    return {};
}

}  // namespace wh::renderer::match_view
