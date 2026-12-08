// SPDX-License-Identifier: GPL-3.0-or-later
// Landscape decor: background sprites drifting with the wind
// (the decor's handler).
#include <match/handlers.hh>
#include <world/wind.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/effects/decor_step.hh>
#include <wh/sim/messages/set_wind_target.hh>

namespace wh::sim {

namespace {

using math::Fixed;

// 0x800000 is a plain number, not a position.
constexpr Fixed WRAP_MARGIN = Fixed::from_int(128);
constexpr std::int32_t WIND_GAIN = 10;

Fixed scaled(Fixed value, std::int32_t factor) { return Fixed::from_raw(math::wrapping_mul(value.raw(), factor)); }

}  // namespace

void step_decor(DecorBlock& block, Fixed map_left, Fixed map_right) {
    block.frame = math::wrapping_add(block.frame, block.frame_step);
    const Fixed wind = block.wind;
    block.x += block.drift + scaled(wind, WIND_GAIN);
    const Fixed leftmost = map_left - WRAP_MARGIN;
    const Fixed rightmost = map_right + WRAP_MARGIN;
    if (block.x < leftmost) {
        block.x = rightmost;
    } else if (block.x > rightmost) {
        block.x = leftmost;
    }

    block.wind = ease_wind(wind, block.target_wind);
}

void receive(Decor& decor, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        step_decor(decor.block, delivery.context().setup.map_left, delivery.context().setup.map_right);
        break;
    case MessageId::SET_WIND_TARGET:
        decor.block.target_wind = decode<SetWindTarget>(message).wind;
        break;
    default:
        break;
    }

    delivery.forward(message);
}

}  // namespace wh::sim
