// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/board.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>

#include <format>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr renderer::SortKey TEXT_KEY{0};
constexpr renderer::SortKey REPLAY_KEY{-2};

// (x << 16) / 2, a signed halving that rounds toward zero.
std::int32_t half_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw() / 2; }

void push_text(renderer::DrawList& list, std::int32_t y, std::int32_t x, const TextResult& text) {
    static_cast<void>(list.push(renderer::ScreenImage{.key = TEXT_KEY,
                                                      .x = Fixed::from_raw(x),
                                                      .y = Fixed::from_raw(y),
                                                      .image = text.image,
                                                      .source_top = 0,
                                                      .source_right = text.width,
                                                      .source_bottom = text.height,
                                                      .blit_flags = 0}));
}

}  // namespace

std::expected<void, TextImageError> draw_board(const BoardScene& scene, BoardPictures& pictures,
                                               renderer::DrawList& list) {
    constexpr std::int32_t BOARD_TOP = 0x38000;
    constexpr std::int32_t REPLAY_PUSH = 10;

    if (scene.line_started) {
        pictures.restart(LineText::BOARD);
    }

    if (!scene.showing) {
        return {};
    }

    const auto drawn = pictures.render(LineText::BOARD, {.text = scene.text,
                                                         .slot = scene.slot,
                                                         .background = scene.background,
                                                         .border = scene.border,
                                                         .alpha = scene.fade});
    if (!drawn) {
        return std::unexpected(drawn.error());
    }

    if (scene.team_only && !scene.team_shown) {
        return {};
    }

    const std::int32_t y =
        wrapping_add(wrapping_add(wrapping_sub(BOARD_TOP, half_of(scene.screen_height)), half_of(drawn->height)),
                     wrapping_mul(scene.replay_slide, REPLAY_PUSH));
    push_text(list, y, 0, *drawn);
    return {};
}

std::string replay_clock_text(std::int32_t match_frames, std::int32_t replay_end) {
    constexpr std::int32_t HUNDREDTHS = 100;
    constexpr std::int32_t PER_MINUTE = 6000;
    constexpr std::int32_t SECONDS_PER_MINUTE = 60;
    std::int32_t left = 0;

    if (match_frames < replay_end) {
        // The product wraps to 32 bits before the divide. The divide is done
        // on 64 bits: MSVC 19.51 at /O2 folds (a - b) * 100 / 50 to
        // (a - b) * 2 and loses the wrap.
        const std::int32_t product = wrapping_mul(wrapping_sub(replay_end, match_frames), HUNDREDTHS);
        left = static_cast<std::int32_t>(std::int64_t{product} / sim::FRAMES_A_SECOND);
    }

    std::string text = std::format("{:02}:{:02}.{:02}", left / PER_MINUTE, (left / HUNDREDTHS) % SECONDS_PER_MINUTE,
                                   left % HUNDREDTHS);
    // The leading zeros become dashes: the minutes', then past the colon
    // (turned to ';') the seconds' first digit.
    constexpr std::size_t COLON = 2;
    constexpr std::size_t CHECKED = 4;

    for (std::size_t at = 0; at < CHECKED; ++at) {
        if (at == COLON) {
            text[COLON] = ';';
            at = COLON + 1;
        }

        if (text[at] != '0') {
            break;
        }

        text[at] = '-';
    }

    return text;
}

std::expected<void, TextImageError> draw_replay_clock(const ReplayClockScene& scene, BoardPictures& pictures,
                                                      renderer::DrawList& list) {
    constexpr std::int32_t INSET = 110;
    constexpr std::uint32_t REPLAY_SPRITE = std::to_underlying(ids::Sprite::REPLAY);
    constexpr std::int32_t BLINK_FRAMES = 25;
    constexpr std::int32_t CLOCK_DROP = 0x300000;
    constexpr std::int32_t CLOCK_SLOT = 6;

    if (scene.replay_slide == 0) {
        return {};
    }

    const std::int32_t slid = wrapping_mul(wrapping_sub(scene.replay_slide, Fixed::ONE_RAW), INSET);
    const std::int32_t x = wrapping_add(half_of(INSET - scene.screen_width), slid);
    const std::int32_t y = wrapping_add(half_of(INSET - scene.screen_height), slid);
    static_cast<void>(list.push(renderer::ScreenSprite{.key = REPLAY_KEY,
                                                       .x = Fixed::from_raw(x),
                                                       .y = Fixed::from_raw(y),
                                                       .sprite = REPLAY_SPRITE,
                                                       .phase = scene.blink / BLINK_FRAMES}));
    const auto drawn =
        pictures.render(LineText::REPLAY_CLOCK, {.text = replay_clock_text(scene.match_frames, scene.replay_end),
                                                 .slot = CLOCK_SLOT,
                                                 .background = scene.background,
                                                 .border = scene.border,
                                                 .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(drawn.error());
    }

    push_text(list, wrapping_add(y, CLOCK_DROP), x, *drawn);
    return {};
}

}  // namespace wh::renderer::match_view
