// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/phone.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/chat_line.hh>

#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t FIRST_GROUP = 16;  // the chat's group targets, 16 to 21
constexpr std::int32_t LAST_GROUP = 21;
constexpr std::uint32_t SIGN_SPRITE = std::to_underlying(ids::Sprite::NETBREAK);
constexpr std::uint32_t PHONE_SPRITE = std::to_underlying(ids::Sprite::PHONE);
constexpr std::int32_t SIGN_INSET = 32;     // the sign's middle past the right edge, slid out
constexpr std::uint32_t SIGN_SLIDE_SHIFT = 10;
constexpr std::uint32_t SIGN_SLIDE_SCALE = 6;
constexpr std::int32_t SIGN_TOP = 16;  // its middle below the top
constexpr std::int32_t PHONE_INSET = 35;  // its middle in from the side and, slid out, above the top
constexpr std::int32_t PHONE_DROP = 70;   // how far it slides down
constexpr std::int32_t FRAMES_A_PHASE = 50;
constexpr std::uint32_t LOW_WORD = 0xFFFF;

}  // namespace

bool slew_toward(std::int32_t target, std::int32_t& value, std::int32_t least, std::int32_t decay) {
    const std::int32_t from = value;
    const std::int64_t product = static_cast<std::int64_t>(decay) * wrapping_sub(target, from);
    const auto share =
        wrapping_abs(static_cast<std::int32_t>(static_cast<std::uint64_t>(product) >> Fixed::WHOLE_SHIFT));
    std::int32_t step = share > least ? share : least;
    const bool there = from == target;
    if (wrapping_abs(wrapping_sub(target, from)) <= step) {
        value = target;
        return there;
    }

    if (target < from) {
        step = wrapping_sub(0, step);
    }

    value = wrapping_add(from, step);
    return there;
}

void Phone::hear_chat(std::int32_t sender, std::int32_t target, std::int32_t local_player) {
    const bool for_us = target < 0 || (target >= FIRST_GROUP && target <= LAST_GROUP) || local_player == sender ||
                        local_player == target;
    if (for_us) {
        ringing_ = RING_TIME;
    }
}

void Phone::hear(std::span<const sim::Command> commands, std::int32_t local_player) {
    for (const sim::Command& command : commands) {
        if (command.id != sim::MessageId::CHAT) {
            continue;
        }

        const auto line =
            sim::decode<sim::ChatLine>({.id = command.id, .payload = command.payload, .size = command.size});
        hear_chat(line.sender, line.target, local_player);
    }
}

void Phone::timing(const EngineSlew& slew, bool kept_back) {
    if (ringing_ != 0) {
        const std::int32_t left = wrapping_sub(ringing_, slew.slice);
        ringing_ = left < 0 ? 0 : left;
    }

    const std::int32_t target = kept_back || ringing_ == 0 ? 0 : Fixed::ONE_RAW;
    static_cast<void>(slew_toward(target, slide_, slew.least, slew.decay));
}

std::array<std::optional<renderer::driver::DrawSprite>, 2> Phone::sprites(std::int32_t screen_width,
                                                                          std::int32_t screen_height,
                                                                          std::int32_t time_shown, std::int32_t lean,
                                                                          bool disabled, std::int32_t sign_slide) {
    const std::int32_t phase = time_shown / FRAMES_A_PHASE;
    const std::int32_t sign_x = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(wrapping_sub(
            static_cast<std::int32_t>(static_cast<std::uint32_t>(screen_width / 2 + SIGN_INSET) << SIGN_SLIDE_SHIFT),
            sign_slide))
        << SIGN_SLIDE_SCALE);
    std::array<std::optional<renderer::driver::DrawSprite>, 2> drawn{};
    drawn[0] =
        renderer::driver::DrawSprite{.x = Fixed::from_raw(sign_x),
                                     .y = Fixed::from_int(SIGN_TOP - (screen_height / 2)),
                                     .sprite = SIGN_SPRITE,
                                     .phase = static_cast<std::int32_t>(static_cast<std::uint32_t>(phase) & LOW_WORD)};

    if (slide_ == 0) {
        side_ = lean > 0 ? 1 : -1;
    }

    if (disabled || slide_ <= 0) {
        return drawn;
    }

    drawn[1] = renderer::driver::DrawSprite{
        .x = Fixed::from_int(wrapping_mul(side_, screen_width / 2 - PHONE_INSET)),
        .y = Fixed::from_raw(
            wrapping_sub(wrapping_mul(PHONE_DROP, slide_),
                         static_cast<std::int32_t>(static_cast<std::uint32_t>(screen_height / 2 + PHONE_INSET)
                                                   << Fixed::WHOLE_SHIFT))),
        .sprite = PHONE_SPRITE,
        .phase = phase};
    return drawn;
}

}  // namespace wh::renderer::match_view
