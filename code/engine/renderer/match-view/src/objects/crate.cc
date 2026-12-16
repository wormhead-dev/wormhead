// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/objects/objects.hh>

#include <algorithm>
#include <format>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::int32_t BLINK_FRAMES = 25;

bool blinking(std::int32_t frame_count) { return ((frame_count / BLINK_FRAMES) & 1) != 0; }

Fixed raw(std::int32_t value) { return Fixed::from_raw(value); }

}  // namespace

bool weapon_name_blinks(ids::Weapon weapon, bool select_worm_flashes) {
    using enum ids::Weapon;

    switch (weapon) {
    case EARTH_QUAKE:
    case SUICIDE_BOMBER:
    case POSTAL_STRIKE:
    case MINE_STRIKE:
    case MOLE_SQUADRON:
    case BRIDGEKIT:
    case SCALES:
    case SUPER_BANANA:
    case SALLY_ARMY:
    case MB_BOMB:
    case MING_VASE:
    case SHEEP_STRIKE:
    case CARPET_BOMB:
    case DONKEY:
    case NUCLEAR_BOMB:
    case ARMAGEDDON:
    case FREEZE:
    case MAGIC_BULLET:
        return true;
    default:
        return weapon == SELECT_WORM && select_worm_flashes;
    }
}

CrateSprite crate_sprite(const CrateScene& crate) {
    constexpr std::uint32_t TARGETS = std::to_underlying(ids::Sprite::TARGETS);
    constexpr std::uint32_t TARGET_WORM = std::to_underlying(ids::Sprite::TARGETW);
    constexpr std::uint32_t PHASE_BITS = 0xFFFF;
    const auto variant = [&](std::uint32_t plain, std::uint32_t ending) { return crate.ends_match ? ending : plain; };
    std::uint32_t sprite = 0;

    switch (crate.look) {
    case sim::CrateKind::WEAPON:
        sprite = variant(std::to_underlying(ids::Sprite::WCRATE1), std::to_underlying(ids::Sprite::WCRATEV));
        break;
    case sim::CrateKind::HEALTH:
        sprite = variant(std::to_underlying(ids::Sprite::MCRATE1), std::to_underlying(ids::Sprite::MCRATEV));
        break;
    case sim::CrateKind::TIMED:
        if (crate.target == CrateTarget::PLAIN) {
            sprite = TARGETS + (crate.ends_match ? 1 : 0);
        } else if (crate.target == CrateTarget::WORM) {
            sprite = TARGET_WORM + (crate.ends_match ? 1 : 0);
        }

        break;
    case sim::CrateKind::UTILITY:
        sprite = variant(std::to_underlying(ids::Sprite::UCRATE1), std::to_underlying(ids::Sprite::UCRATEV));
        break;
    case sim::CrateKind::WEAPONS:
        sprite = std::to_underlying(ids::Sprite::DONOR);
        break;
    default:
        break;
    }

    std::int32_t phase = crate.sway;
    const auto pick = [&](std::uint32_t weapon, std::uint32_t health, std::uint32_t utility) {
        if (crate.look == sim::CrateKind::WEAPON) {
            sprite = weapon;
        } else if (crate.look == sim::CrateKind::HEALTH) {
            sprite = health;
        } else if (crate.look == sim::CrateKind::UTILITY) {
            sprite = utility;
        }
    };

    if (crate.state == sim::CrateState::DROPPING) {
        pick(std::to_underlying(ids::Sprite::WCRATE0), std::to_underlying(ids::Sprite::MCRATE0),
             std::to_underlying(ids::Sprite::UCRATE0));
        phase = wrapping_sub(OPAQUE, crate.parachute_wait);
    } else if (crate.state == sim::CrateState::PARACHUTE) {
        pick(std::to_underlying(ids::Sprite::WCRATE2), std::to_underlying(ids::Sprite::MCRATE2),
             std::to_underlying(ids::Sprite::UCRATE2));
    } else if (crate.state == sim::CrateState::SINKING) {
        sprite = underwater_sprite(sprite);
    }

    return {.sprite = sprite, .phase = static_cast<std::int32_t>(static_cast<std::uint32_t>(phase) & PHASE_BITS)};
}

// Over a weapon or utility crate, while labelled and with every crate's
// contents shown or the precise readouts, its weapon's name 32 pixels up
// (blinking for a super weapon); the crate, a donor card 4 pixels up; and a
// timed crate's fuse in seconds, red in its last three.
std::expected<void, ObjectDrawError> draw_crate(const CrateScene& crate, ObjectPictures& pictures,
                                                renderer::DrawList& list) {
    constexpr std::int32_t LABEL_KEY = 0xD0200;
    constexpr std::int32_t CRATE_KEY = 0xB0000;
    constexpr std::int32_t DONOR_KEY = 0xF0000;
    constexpr std::int32_t NAME_LIFT = 0x200000;
    constexpr std::int32_t DONOR_LIFT = 0x40000;
    constexpr std::int32_t FUSE_OFFSET = 0x180000;
    constexpr std::uint32_t SEE_THROUGH = 0x4000000;  // through the second blend table
    constexpr std::int32_t NAME_SLOT = 7;
    constexpr std::int32_t WARNING_SLOT = 6;
    constexpr std::int32_t CALM_FUSE_MS = 3000;
    constexpr std::int32_t MS_A_SECOND = 1000;
    const std::int32_t doubled = wrapping_mul(crate.handle, 2);
    const bool named_look = crate.look == sim::CrateKind::WEAPON || crate.look == sim::CrateKind::UTILITY;
    if (named_look && labels_shown(crate.labels) && (crate.labels.contents_shown || crate.labels.precise)) {
        std::string_view name = "???";
        std::int32_t slot = NAME_SLOT;

        if (crate.weapon != ids::Weapon::NONE) {
            name = crate.weapon_name;

            if (weapon_name_blinks(crate.weapon, crate.select_worm_flashes) && blinking(crate.labels.frame_count)) {
                slot = WARNING_SLOT;
            }
        }

        const auto drawn = pictures.render(ObjectText::CRATE_CONTENTS, {.text = name,
                                                                        .slot = slot,
                                                                        .background = crate.labels.background,
                                                                        .border = crate.labels.border,
                                                                        .alpha = OPAQUE});
        if (!drawn) {
            return std::unexpected(object_error(drawn.error()));
        }

        static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{wrapping_add(doubled, LABEL_KEY)},
                                                         .x = crate.x,
                                                         .y = raw(wrapping_sub(crate.y.raw(), NAME_LIFT)),
                                                         .image = drawn->image,
                                                         .source_right = drawn->width,
                                                         .source_bottom = drawn->height,
                                                         .blit_flags = crate.labels.tags_see_through ? SEE_THROUGH : 0},
                                    true));
    }

    const CrateSprite sprite = crate_sprite(crate);
    const bool donor = crate.look == sim::CrateKind::WEAPONS;
    static_cast<void>(
        list.push(renderer::WorldSprite{.key = renderer::SortKey{wrapping_add(doubled, donor ? DONOR_KEY : CRATE_KEY)},
                                        .x = crate.x,
                                        .y = donor ? raw(wrapping_sub(crate.y.raw(), DONOR_LIFT)) : crate.y,
                                        .sprite = sprite.sprite,
                                        .phase = sprite.phase}));

    if (crate.fuse_ms == 0 || crate.drowned) {
        return {};
    }

    const std::string seconds = std::format("{}", wrapping_add(crate.fuse_ms, MS_A_SECOND - 1) / MS_A_SECOND);
    TextRequest request{.text = seconds,
                        .slot = WARNING_SLOT,
                        .background = crate.labels.background,
                        .border = crate.labels.border,
                        .alpha = OPAQUE};

    if (crate.fuse_ms < CALM_FUSE_MS) {
        request.slot = 0;
        request.border = blinking(crate.labels.frame_count) ? crate.labels.highlight : crate.labels.border;
    }

    const auto drawn = pictures.render(ObjectText::CRATE_TIMER, request);
    if (!drawn) {
        return std::unexpected(object_error(drawn.error()));
    }

    static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{wrapping_add(doubled, CRATE_KEY)},
                                                     .x = raw(wrapping_sub(crate.x.raw(), FUSE_OFFSET)),
                                                     .y = raw(wrapping_sub(crate.y.raw(), FUSE_OFFSET)),
                                                     .image = drawn->image,
                                                     .source_right = drawn->width,
                                                     .source_bottom = drawn->height,
                                                     .blit_flags = 0},
                                true));
    return {};
}

// The crate's off-screen pointer.
std::expected<void, ObjectDrawError> draw_crate_pointer(const CratePointerScene& crate, ObjectPictures& pictures,
                                                        renderer::DrawList& list) {
    constexpr std::int32_t MARGIN = 0x800000;  // 128 px
    constexpr std::int32_t FIRST_KEY = 0x100;
    constexpr std::uint32_t MARKER = std::to_underlying(ids::Sprite::CMARKER);
    constexpr std::int32_t MARKER_BACK = 5;  // 32 px along the way back
    constexpr std::int32_t DISTANCE_BACK = 6;  // 64 px
    constexpr std::int32_t TENS = 10;
    constexpr std::int32_t DISTANCE_SLOT = 6;
    constexpr std::int32_t FACING_BACK = 0x8000;

    if (!crate.counted && !crate.every_crate) {
        return {};
    }

    const auto half = [](std::int32_t size) { return Fixed::from_int(size / 2).raw(); };
    const std::int32_t half_width = half(crate.view_width);
    const std::int32_t half_height = half(crate.view_height);
    const std::int32_t left = wrapping_add(wrapping_sub(crate.view_x.raw(), half_width), MARGIN);
    const std::int32_t right = wrapping_sub(wrapping_add(half_width, crate.view_x.raw()), MARGIN);
    const std::int32_t top = wrapping_add(wrapping_sub(crate.view_y.raw(), half_height), MARGIN);
    const std::int32_t bottom = wrapping_sub(wrapping_add(half_height, crate.view_y.raw()), MARGIN);
    const std::int32_t x = crate.x.raw();
    const std::int32_t y = crate.y.raw();
    if (x >= left && x <= right && y >= top && y <= bottom) {
        return {};
    }

    // Clamped to the left then the right edge, the top then the bottom.
    const std::int32_t edge_x = std::min(std::max(x, left), right);
    const std::int32_t edge_y = std::min(std::max(y, top), bottom);
    const auto way_back = [&] {
        Fixed dx = raw(wrapping_sub(x, edge_x));
        Fixed dy = raw(wrapping_sub(y, edge_y));
        const Fixed length = math::normalize(dx, dy, crate.logic_version);
        return std::tuple{length, dx.raw(), dy.raw()};
    };
    const auto [length, unit_x, unit_y] = way_back();
    // WA.exe faces a zero way back to 0; past an edge the way back never is.
    const std::int32_t facing = FACING_BACK - math::atan2(raw(unit_x), raw(math::wrapping_neg(unit_y))).units;
    const renderer::SortKey key{wrapping_add(wrapping_mul(crate.handle, 4), FIRST_KEY)};
    const auto back = [](std::int32_t edge, std::int32_t unit, std::int32_t shift) {
        return raw(wrapping_sub(edge, static_cast<std::int32_t>(static_cast<std::uint32_t>(unit) << shift)));
    };
    static_cast<void>(list.push(renderer::WorldSprite{.key = key,
                                                      .x = back(edge_x, unit_x, MARKER_BACK),
                                                      .y = back(edge_y, unit_y, MARKER_BACK),
                                                      .sprite = MARKER,
                                                      .phase = facing},
                                true));
    const std::string distance = std::format("{}", length.whole() / TENS);
    const auto drawn = pictures.render(ObjectText::CRATE_DISTANCE, {.text = distance,
                                                                    .slot = DISTANCE_SLOT,
                                                                    .background = crate.background,
                                                                    .border = crate.border,
                                                                    .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(object_error(drawn.error()));
    }

    // The way back is worked out again from the same place.
    const auto [again, unit_x2, unit_y2] = way_back();
    static_cast<void>(again);
    static_cast<void>(list.push(renderer::WorldImage{.key = key,
                                                     .x = back(edge_x, unit_x2, DISTANCE_BACK),
                                                     .y = back(edge_y, unit_y2, DISTANCE_BACK),
                                                     .image = drawn->image,
                                                     .source_right = drawn->width,
                                                     .source_bottom = drawn->height,
                                                     .blit_flags = 0},
                                true));
    return {};
}

}  // namespace wh::renderer::match_view
