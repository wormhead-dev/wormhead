// SPDX-License-Identifier: GPL-3.0-or-later
#include <effects/decor_construct.hh>

#include <manager/event_listener_construct.hh>

#include <wh/math/random.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/effects/decor_scatter.hh>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;

constexpr std::uint32_t LAYOUT_SEED = 0x12345678;
constexpr std::int32_t DECOR_COUNT = 32;
constexpr std::int32_t BORDERED_DECOR_COUNT = 10;
constexpr std::int32_t FIRST_DEPTH = 0x190000;  // 25.0, less one raw unit per sprite

// The three sprites by kind, with how fast each animates.
struct DecorSprite {
    std::int32_t frame_step;
    std::int32_t sprite;
};

constexpr std::array<DecorSprite, 3> DECOR_SPRITES{{{512, 616}, {358, 617}, {204, 618}}};

}  // namespace

std::vector<DecorBlock> scatter_decor(Fixed map_left, Fixed map_right, std::int32_t map_height, bool has_border) {
    // The bounds' difference shifted down by 16 signed, the left bound's whole part
    // as a signed word.
    const std::int32_t width = (map_right - map_left).whole();
    assert(width != 0);
    const auto left = static_cast<std::int32_t>(static_cast<std::int16_t>(map_left.whole()));
    const std::int32_t count = has_border ? BORDERED_DECOR_COUNT : DECOR_COUNT;
    const std::int32_t top = has_border ? 0 : -256;
    math::Lcg random(LAYOUT_SEED);
    std::vector<DecorBlock> blocks;
    blocks.reserve(static_cast<std::size_t>(count));

    for (std::int32_t index = 0; index < count; ++index) {
        const auto x_roll = static_cast<std::int32_t>(random.state() & 0xFFFFu);
        const std::int32_t x = wrapping_add(x_roll % width, left);
        const std::uint32_t drift_roll = random.next();
        const std::int32_t y =
            wrapping_add(wrapping_add(math::wrapping_mul(map_height / 10, index) / count, top), map_height / 16);
        auto drift = static_cast<std::int32_t>((drift_roll & 0xFFFFu) + 0x8000u);

        if ((random.next() & 0x10000u) != 0) {
            drift = math::wrapping_neg(drift);
        }

        random.next();
        const DecorSprite& look = DECOR_SPRITES[static_cast<std::size_t>(2 - 3 * index / count)];
        const Fixed decor_x = Fixed::from_raw(math::wrapping_mul(x, Fixed::ONE_RAW));
        const Fixed decor_y = Fixed::from_raw(math::wrapping_mul(y, Fixed::ONE_RAW));
        blocks.push_back({.depth = Fixed::from_raw(FIRST_DEPTH - index),
                          // The low word of y + x, both whole pixels in 16.16.
                          .frame = static_cast<std::uint16_t>(wrapping_add(decor_y.raw(), decor_x.raw())),
                          .frame_step = look.frame_step,
                          .sprite = look.sprite,
                          .x = decor_x,
                          .y = decor_y,
                          .drift = Fixed::from_raw(drift),
                          .wind = {},
                          .target_wind = {}});
    }

    return blocks;
}

void construct_decor(MatchState& match, ObjectId manager) {
    const ObjectId listener =
        construct_listener(match, manager, ListenerKind::DECOR,
                           {MessageId::PRE_PHYSICS, MessageId::FRAME, MessageId::RENDER, MessageId::SET_WIND_TARGET});

    for (const DecorBlock& block :
         scatter_decor(match.setup.map_left, match.setup.map_right, match.setup.map_height, match.setup.has_border)) {
        match.objects.add(listener, Decor{.keys = {}, .block = block});
    }
}

}  // namespace wh::sim
