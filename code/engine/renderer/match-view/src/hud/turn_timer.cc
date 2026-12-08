// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/turn_timer.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/worms/worm_tags.hh>
#include <wh/renderer/raster/clipped.hh>
#include <wh/sim/frame_rate.hh>

#include <format>
#include <string_view>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr renderer::SortKey BEHIND{-1};
constexpr renderer::SortKey TEXT_KEY{0};
constexpr renderer::SortKey BOX_KEY{1};
constexpr renderer::SortKey TENTHS_KEY{2};
constexpr renderer::SortKey SMALL_BOX_KEY{3};

// The left edges, from the screen's left: the clock's column, wider when
// precise.
constexpr std::int32_t CLOCK_COLUMN = 0x260000;
constexpr std::int32_t PRECISE_CLOCK_COLUMN = 0x3A0000;
// The top texts' heights, from the screen's top.
constexpr std::int32_t LIMIT_HEIGHT = 0x560000;
constexpr std::int32_t CLOCK_HEIGHT = 0x410000;
constexpr std::int32_t SPEED_ABOVE_CLOCK = 0x150000;
constexpr std::int32_t SPEED_ABOVE_LIMIT = 0x2A0000;
constexpr std::int32_t LOWERED_BY = 0xA0000;
constexpr std::int32_t PHASE_HEIGHT = 0x3B0000;
constexpr std::int32_t PHASE_LEFT = 0x320000;
constexpr std::int32_t PHASE_PER_SLIDE = 88;
constexpr std::int32_t PRECISE_PHASE_PER_SLIDE = 20;
constexpr std::int32_t BOX_PER_SLIDE = 60;
constexpr std::int32_t BOX_BOTTOM = 0x1E0000;
constexpr std::int32_t BOX_INSET = 0x10000;
constexpr std::int32_t SMALL_BOX_RIGHT = 0x280000;
constexpr std::int32_t SECONDS_CENTRE = 0x170000;
constexpr std::int32_t TENTHS_LEFT = 0x1F0000;
constexpr std::int32_t SUDDEN_DEATH_DROP = 0xA0000;
constexpr std::int32_t COUNTDOWN_LIFT = 0x50000;

constexpr std::int32_t MS_PER_SECOND = 1000;
constexpr std::int32_t MS_ROUND_UP = 999;
constexpr std::int32_t BLINK_WINDOW_MS = 5000;
constexpr std::int32_t BLINK_PERIOD_MS = 250;
constexpr std::int32_t COUNTED_UP_FROM_MS = 32768000;
constexpr std::uint16_t COUNTS_UP = 0x8000;
constexpr std::int32_t NO_LIMIT = 0x7FFFFFFF;
constexpr std::int32_t SECONDS_PER_MINUTE = 60;
constexpr std::int32_t TENTHS = 10;

constexpr std::int32_t SLOT_LIMIT = 0;
constexpr std::int32_t SLOT_SPEED = 1;
constexpr std::int32_t SLOT_PHASE = 6;
constexpr std::int32_t SLOT_CLOCK = 7;
constexpr std::int32_t SLOT_SHOWN = 7;
constexpr std::int32_t SLOT_BLINKING = 6;

// (x << 16) / 2, a signed halving that rounds toward zero.
std::int32_t half_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw() / 2; }

// A record's position as the pusher keeps it: whole pixels.
Fixed at(std::int32_t raw) { return Fixed::from_raw(raw); }

class Drawer {
public:
    Drawer(const TurnTimerScene& scene, TurnTimerPictures& pictures, renderer::DrawList& list)
        : scene_(scene)
        , pictures_(pictures)
        , list_(list) {}

    // The text drawn, then its record queued.
    std::expected<TextResult, TextImageError> text(TimerText which, std::string_view text, std::int32_t slot,
                                                   std::int32_t background, std::int32_t border) {
        return pictures_.render(
            which, {.text = text, .slot = slot, .background = background, .border = border, .alpha = OPAQUE});
    }

    void push(std::int32_t y, renderer::SortKey key, std::int32_t x, renderer::ImageId image, std::int32_t width,
              std::int32_t height) {
        static_cast<void>(list_.push(renderer::ScreenImage{.key = key,
                                                           .x = at(x),
                                                           .y = at(y),
                                                           .image = image,
                                                           .source_top = 0,
                                                           .source_right = width,
                                                           .source_bottom = height,
                                                           .blit_flags = 0}));
    }

    std::expected<void, TextImageError> text_at(TimerText which, std::string_view text, std::int32_t slot,
                                                std::int32_t background, std::int32_t border, std::int32_t y,
                                                renderer::SortKey key, std::int32_t x) {
        const auto drawn = this->text(which, text, slot, background, border);
        if (!drawn) {
            return std::unexpected(drawn.error());
        }

        push(y, key, x, drawn->image, drawn->width, drawn->height);
        return {};
    }

    // The clock or its limit, centred on the clock's column.
    std::expected<void, TextImageError> clock_label(std::int32_t y, TimerText which, std::int32_t slot,
                                                    std::int32_t border, std::int32_t frames, std::int32_t between) {
        const std::int32_t x =
            wrapping_sub(scene_.precise ? PRECISE_CLOCK_COLUMN : CLOCK_COLUMN, half_of(scene_.screen_width));
        std::string shown;

        if (scene_.precise) {
            shown = precise_clock_text(frames, between, scene_.resolution);
        } else {
            constexpr std::int32_t FRAMES_PER_HOUR = 180000;
            constexpr std::int32_t FRAMES_PER_MINUTE = 3000;
            shown =
                std::format("{:02}:{:02}", frames / FRAMES_PER_HOUR, (frames % FRAMES_PER_HOUR) / FRAMES_PER_MINUTE);
        }

        return text_at(which, shown, slot, scene_.background, border, y, BEHIND, x);
    }

    // The small box and the seconds with their tenths.
    std::expected<void, TextImageError> seconds(std::int32_t left, std::int32_t box_y, std::int32_t text_x,
                                                std::int32_t text_y, std::int32_t slot, std::int32_t whole,
                                                std::int32_t remainder) {
        const renderer::IndexedSurface& box = pictures_.box();
        push(box_y, SMALL_BOX_KEY, wrapping_add(left, SMALL_BOX_RIGHT), pictures_.box_image(), box.width(),
             box.height());
        const auto drawn = text(TimerText::COUNTDOWN, decimal(whole), slot, 0, 0);
        if (!drawn) {
            return std::unexpected(drawn.error());
        }

        push(text_y, TEXT_KEY, wrapping_add(wrapping_sub(text_x, half_of(drawn->width)), SECONDS_CENTRE), drawn->image,
             drawn->width, drawn->height);
        const auto tenth = text(TimerText::COUNTDOWN_TENTHS, std::format("{:02}", remainder / TENTHS), slot, 0, 0);
        if (!tenth) {
            return std::unexpected(tenth.error());
        }

        push(text_y, TENTHS_KEY, wrapping_add(wrapping_add(half_of(tenth->width), text_x), TENTHS_LEFT), tenth->image,
             tenth->width, tenth->height);
        return {};
    }

    // The countdown blinks off.
    [[nodiscard]] bool blinks_off() const {
        if (scene_.turn_ended || scene_.retreating || scene_.retreat_ms != 0 || scene_.current_team == 0 ||
            scene_.held) {
            return false;
        }

        return !scene_.blink_held_turn || !scene_.worm_turn_active;
    }

private:
    const TurnTimerScene& scene_;
    TurnTimerPictures& pictures_;
    renderer::DrawList& list_;
};

}  // namespace

void draw_clock_box(renderer::IndexedSurface& box, std::int32_t background, std::int32_t border) {
    const std::int32_t right = box.width() - 1;
    const std::int32_t bottom = box.height() - 1;
    renderer::fill_rect_clipped(box, 0, 0, box.width(), box.height(), background);
    renderer::fill_row_clipped(box, 1, right, 0, border);
    renderer::fill_row_clipped(box, 1, right, bottom, border);
    renderer::fill_column_clipped(box, 0, 1, bottom, border);
    renderer::fill_column_clipped(box, right, 1, bottom, border);
    box.put_pixel(1, 1, border);
    box.put_pixel(right - 1, 1, border);
    box.put_pixel(1, bottom - 1, border);
    box.put_pixel(right - 1, bottom - 1, border);
    box.put_pixel(0, 0, 0);
    box.put_pixel(right, 0, 0);
    box.put_pixel(0, bottom, 0);
    box.put_pixel(right, bottom, 0);
}

std::string precise_clock_text(std::int32_t frames, std::int32_t between, std::int32_t resolution) {
    constexpr std::int32_t FRAMES_PER_HOUR = 180000;
    constexpr std::int32_t FRAMES_PER_MINUTE = 3000;
    constexpr std::uint64_t ONE_SECOND = 0x320000;  // 50 frames, 16.16
    const std::int32_t hours = frames / FRAMES_PER_HOUR;
    const std::int32_t minutes = (frames % FRAMES_PER_HOUR) / FRAMES_PER_MINUTE;
    const std::int32_t in_minute = (frames % FRAMES_PER_HOUR) % FRAMES_PER_MINUTE;
    const std::int32_t secs = in_minute / sim::FRAMES_A_SECOND;
    // The frame's part of the second, sign-extended, then scaled and divided
    // with an unsigned 64-bit multiply and divide.
    const std::int32_t part = wrapping_add(Fixed::from_int(in_minute % sim::FRAMES_A_SECOND).raw(), between);
    const auto wide = static_cast<std::uint64_t>(static_cast<std::int64_t>(part));
    const auto digits = [&](std::uint64_t scale, std::uint64_t bias) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(((wide * scale) + bias) / ONE_SECOND));
    };
    constexpr int TWO_DIGITS = 2;
    constexpr int THREE_DIGITS = 3;

    if (resolution == TWO_DIGITS) {
        return std::format("{:02}:{:02}:{:02}.{:02}", hours, minutes, secs, digits(100, 50));
    }

    if (resolution == THREE_DIGITS) {
        return std::format("{:02}:{:02}:{:02}.{:03}", hours, minutes, secs, digits(1000, 500));
    }

    return std::format("{:02}:{:02}:{:02}.{:04}", hours, minutes, secs, digits(10000, 0));
}

std::string speed_text(std::int32_t speed, bool precise) {
    constexpr char TIMES = '\xD7';
    const int places = precise ? 5 : 3;
    std::uint64_t scale = 1;
    for (int place = 0; place < places; ++place) {
        scale *= 10;
    }

    // The exact value, |speed| / 65536, rounded half away from zero.
    const std::uint64_t magnitude =
        speed < 0 ? static_cast<std::uint64_t>(-static_cast<std::int64_t>(speed)) : static_cast<std::uint64_t>(speed);
    constexpr std::uint64_t ONE = 0x10000;
    const std::uint64_t scaled = ((magnitude * scale) + (ONE / 2)) / ONE;
    std::string text = std::format("{}{}.{:0{}}", speed < 0 ? "-" : "", scaled / scale, scaled % scale, places);
    text.push_back(TIMES);
    return text;
}

std::expected<void, TextImageError> draw_turn_timer(const TurnTimerScene& scene, TurnTimerState& state,
                                                    TurnTimerPictures& pictures, renderer::DrawList& list) {
    Drawer draw(scene, pictures, list);
    const std::int32_t lowered = scene.lowered ? LOWERED_BY : 0;
    const std::int32_t half_width = half_of(scene.screen_width);
    const std::int32_t half_height = half_of(scene.screen_height);
    const std::int32_t clock_column_x = wrapping_sub(scene.precise ? PRECISE_CLOCK_COLUMN : CLOCK_COLUMN, half_width);

    if (scene.clock_limit > 0 && scene.clock_limit_off == 0) {
        const auto drawn =
            draw.clock_label(wrapping_sub(wrapping_sub(half_height, lowered), LIMIT_HEIGHT), TimerText::CLOCK_LIMIT,
                             SLOT_LIMIT, scene.limit_border, scene.clock_limit, 0);
        if (!drawn) {
            return drawn;
        }
    }

    if (scene.speed != OPAQUE) {
        const std::int32_t above = scene.clock_limit <= 0 ? SPEED_ABOVE_CLOCK : SPEED_ABOVE_LIMIT;
        const std::int32_t y = wrapping_sub(wrapping_sub(wrapping_sub(half_height, above), lowered), CLOCK_HEIGHT);
        const auto drawn = draw.text_at(TimerText::SPEED, speed_text(scene.speed, scene.precise), SLOT_SPEED,
                                        scene.background, scene.speed_border, y, TEXT_KEY, clock_column_x);
        if (!drawn) {
            return drawn;
        }
    }

    {
        const auto drawn =
            draw.clock_label(wrapping_sub(wrapping_sub(half_height, lowered), CLOCK_HEIGHT), TimerText::CLOCK,
                             SLOT_CLOCK, scene.clock_border, scene.match_frames, scene.between_frames);
        if (!drawn) {
            return drawn;
        }
    }

    if (scene.shown_team == 0) {
        return {};
    }

    if (scene.lowered) {
        std::int32_t x = wrapping_sub(wrapping_sub(wrapping_mul(PHASE_PER_SLIDE, scene.slide), half_width), PHASE_LEFT);

        if (scene.precise) {
            x = wrapping_add(x, wrapping_mul(PRECISE_PHASE_PER_SLIDE, scene.slide));
        }

        // The leading spaces become dashes (a number always has a digit).
        std::string phase = std::format("{:5}", scene.phase_value);
        const std::size_t spaces = phase.find_first_not_of(' ');
        phase.replace(0, spaces, spaces, '-');
        const auto drawn = draw.text_at(TimerText::PHASE, phase, SLOT_PHASE, scene.background, scene.team_border,
                                        wrapping_sub(half_height, PHASE_HEIGHT), BEHIND, x);
        if (!drawn) {
            return drawn;
        }
    }

    const std::int32_t left = wrapping_sub(CLOCK_COLUMN, half_width);
    std::int32_t box_y = 0;

    if (scene.precise && (scene.slide_target != 0 || scene.retreating || scene.retreat_ms != 0)) {
        box_y = wrapping_sub(half_height, BOX_BOTTOM);
    } else if (scene.precise) {
        box_y = wrapping_add(wrapping_sub(half_height, wrapping_mul(BOX_PER_SLIDE, scene.slide < 0 ? 0 : scene.slide)),
                             BOX_BOTTOM);
    } else {
        box_y = wrapping_add(wrapping_sub(half_height, wrapping_mul(BOX_PER_SLIDE, scene.slide)), BOX_BOTTOM);
    }

    const std::int32_t turn_ms = scene.turn_ms;
    const bool tick = turn_ms <= BLINK_WINDOW_MS && ((turn_ms / BLINK_PERIOD_MS) & 1) != 0;
    std::int32_t countdown_slot = 0;
    if (turn_ms != 0) {
        countdown_slot = draw.blinks_off() ? (tick ? 0 : SLOT_BLINKING) : (tick ? SLOT_SHOWN + 1 : SLOT_SHOWN);
    }

    renderer::IndexedSurface& box = pictures.box();

    if (state.box_team != scene.shown_team) {
        draw_clock_box(box, scene.background, scene.team_border);
        state.box_team = scene.shown_team;
    }

    draw.push(box_y, BOX_KEY, left, pictures.box_image(), box.width(), box.height());

    const std::int32_t text_x = wrapping_add(left, BOX_INSET);
    std::int32_t text_y = wrapping_add(box_y, BOX_INSET);

    if (scene.precise && scene.current_team != 0 && !scene.turn_ending && !scene.retreating && scene.retreat_ms != 0) {
        return draw.seconds(left, box_y, text_x, text_y, 0, scene.retreat_ms / MS_PER_SECOND,
                            scene.retreat_ms % MS_PER_SECOND);
    }

    if (scene.sudden_death_clock || scene.precise) {
        const std::int32_t lifted = wrapping_sub(box_y, COUNTDOWN_LIFT);
        const std::int32_t sudden_death =
            scene.precise ? scene.sudden_death_ms : wrapping_add(scene.sudden_death_ms, MS_ROUND_UP);
        const std::int32_t whole = sudden_death / MS_PER_SECOND;
        const std::int32_t remainder = sudden_death % MS_PER_SECOND;
        const std::string minutes = std::format("{:02}:{:02}", whole / SECONDS_PER_MINUTE, whole % SECONDS_PER_MINUTE);
        const std::int32_t slot = scene.sudden_death_ms != 0 ? SLOT_SHOWN - (draw.blinks_off() ? 1 : 0) : 0;
        const std::int32_t y = wrapping_add(box_y, SUDDEN_DEATH_DROP);

        if (scene.precise) {
            const auto drawn = draw.text(TimerText::SUDDEN_DEATH, minutes, slot, 0, 0);
            if (!drawn) {
                return std::unexpected(drawn.error());
            }

            draw.push(y, TEXT_KEY, wrapping_add(wrapping_sub(text_x, half_of(drawn->width)), SECONDS_CENTRE),
                      drawn->image, drawn->width, drawn->height);
            const auto tenth =
                draw.text(TimerText::SUDDEN_DEATH_TENTHS, std::format("{:02}", remainder / TENTHS), slot, 0, 0);
            if (!tenth) {
                return std::unexpected(tenth.error());
            }

            draw.push(y, TENTHS_KEY, wrapping_add(wrapping_add(half_of(tenth->width), text_x), TENTHS_LEFT),
                      tenth->image, tenth->width, tenth->height);
        } else {
            const auto drawn = draw.text_at(TimerText::SUDDEN_DEATH, minutes, slot, 0, 0, y, TEXT_KEY, text_x);
            if (!drawn) {
                return drawn;
            }
        }

        text_y = lifted;
    }

    std::string countdown;

    if (turn_ms < COUNTED_UP_FROM_MS) {
        if (scene.precise) {
            return draw.seconds(left, box_y, text_x, text_y, countdown_slot, turn_ms / MS_PER_SECOND,
                                turn_ms % MS_PER_SECOND);
        }

        countdown = decimal(wrapping_add(turn_ms, MS_ROUND_UP) / MS_PER_SECOND);
    } else {
        const std::int32_t limit =
            scene.turn_time >= COUNTS_UP ? static_cast<std::int32_t>(scene.turn_time) * MS_PER_SECOND : NO_LIMIT;
        const std::int32_t left_ms = wrapping_sub(limit, turn_ms);

        if (scene.precise) {
            return draw.seconds(left, box_y, text_x, text_y, countdown_slot, left_ms / MS_PER_SECOND,
                                left_ms % MS_PER_SECOND);
        }

        countdown = decimal(left_ms / MS_PER_SECOND);
    }

    return draw.text_at(TimerText::COUNTDOWN, countdown, countdown_slot, 0, 0, text_y, TEXT_KEY, text_x);
}

}  // namespace wh::renderer::match_view
