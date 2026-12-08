// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/camera/camera_view.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::uint32_t WHOLE_MASK = 0xFFFF0000;
constexpr std::int32_t SNAP = 13107;
// Message PRESENTATION moves record 1 a fifth of the way (0.8 kept).
constexpr std::int32_t TICK_WEIGHT = 52428;
// Message RENDER: e to the -0.2231 a step's part (ln 0.8 to 9 places in WA.exe).
constexpr double PART_RATE = -0.2231435513142098;
constexpr double SCALE = 65536.0;
constexpr std::int32_t LOWEST = std::numeric_limits<std::int32_t>::min();
// A level is kept for 50 frames; reason 13 is the least wanted.
constexpr std::int32_t LEVEL_LAPSE = 50;
constexpr std::int32_t LAST_REASON = 13;
constexpr std::int32_t HIGHEST = std::numeric_limits<std::int32_t>::max();
// The hold a move of the pointer leaves.
constexpr std::int32_t PAN_HOLD = 100;

// The pointer's move: the pixels shifted up 16 (wrapping, as WA.exe's shift
// does), added to the target's axis saturating.
Fixed panned(Fixed at, std::int32_t pixels) {
    const auto moved = Fixed::from_int(pixels).raw();
    const std::int64_t sum = std::int64_t{at.raw()} + moved;
    return Fixed::from_raw(static_cast<std::int32_t>(std::clamp<std::int64_t>(sum, LOWEST, HIGHEST)));
}

// The signed 64-bit product, shifted right 16 as unsigned and kept to 32
// bits.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    const std::int64_t product = static_cast<std::int64_t>(a) * b;
    return static_cast<std::int32_t>(static_cast<std::uint64_t>(product) >> Fixed::WHOLE_SHIFT);
}

// The sum in 64 bits, halved, as the game takes a box's middle.
std::int32_t middle(std::int32_t low, std::int32_t high) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(low) + high) / 2);
}

// (pixels << 16) / 2, as the clamps compute half a view.
std::int32_t half_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw() / 2; }

}  // namespace

bool advance_camera(CameraPoint& start, CameraPoint target, std::int32_t weight) {
    const auto to_x = static_cast<std::int32_t>(static_cast<std::uint32_t>(target.x.raw()) & WHOLE_MASK);
    const auto to_y = static_cast<std::int32_t>(static_cast<std::uint32_t>(target.y.raw()) & WHOLE_MASK);
    std::int32_t x = wrapping_add(scaled(Fixed::ONE_RAW - weight, to_x), scaled(weight, start.x.raw()));
    std::int32_t y = wrapping_add(scaled(weight, start.y.raw()), scaled(Fixed::ONE_RAW - weight, to_y));
    if (wrapping_abs(wrapping_sub(to_x, x)) < SNAP) {
        x = to_x;
    }

    if (wrapping_abs(wrapping_sub(to_y, y)) < SNAP) {
        y = to_y;
    }

    start = {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)};
    return x == to_x && y == to_y;
}

std::int32_t drawn_part_weight(std::int32_t drawn_part) {
    return static_cast<std::int32_t>(std::exp(static_cast<double>(drawn_part) * PART_RATE / SCALE) * SCALE);
}

void fit_camera_box(CameraPoint& centre, std::int32_t half_width, std::int32_t half_height, const FocusBox& box) {
    const std::int32_t reach_x = half_of(half_width);
    const std::int32_t reach_y = half_of(half_height);
    std::int32_t x = centre.x.raw();
    std::int32_t y = centre.y.raw();
    // The view's middle, saturated at the ends of the range.
    const std::int32_t left = x >= wrapping_add(reach_x, LOWEST) ? x - reach_x : LOWEST;
    const std::int32_t right = x <= HIGHEST - reach_x ? x + reach_x : HIGHEST;
    const std::int32_t top = y >= wrapping_add(reach_y, LOWEST) ? y - reach_y : LOWEST;
    const std::int32_t bottom = y <= HIGHEST - reach_y ? y + reach_y : HIGHEST;
    std::int32_t box_left = box.left.raw();
    std::int32_t box_right = box.right.raw();
    std::int32_t box_top = box.top.raw();
    std::int32_t box_bottom = box.bottom.raw();
    // A box larger than the middle is shrunk toward the centre.
    std::int32_t fit = Fixed::ONE_RAW;

    if (wrapping_sub(box_right, box_left) > wrapping_sub(right, left)) {
        fit = math::fixed_divide(wrapping_sub(right, left), wrapping_sub(box_right, box_left)).value();
    }

    if (wrapping_sub(box_bottom, box_top) > wrapping_sub(bottom, top)) {
        fit = std::min(fit, math::fixed_divide(wrapping_sub(bottom, top), wrapping_sub(box_bottom, box_top)).value());
    }

    if (fit != Fixed::ONE_RAW) {
        box_left = wrapping_add(x, scaled(fit, wrapping_sub(box_left, x)));
        box_right = wrapping_add(x, scaled(fit, wrapping_sub(box_right, x)));
        box_top = wrapping_add(y, scaled(fit, wrapping_sub(box_top, y)));
        box_bottom = wrapping_add(y, scaled(fit, wrapping_sub(box_bottom, y)));
    }

    if (box_left < left) {
        x = wrapping_add(x, wrapping_sub(box_left, left));
    } else if (box_right > right) {
        x = wrapping_add(x, wrapping_sub(box_right, right));
    }

    if (box_top < top) {
        y = wrapping_add(y, wrapping_sub(box_top, top));
    } else if (box_bottom > bottom) {
        y = wrapping_add(y, wrapping_sub(box_bottom, bottom));
    }

    centre = {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)};
}

void clamp_camera(CameraPoint& point, const CameraBounds& bounds) {
    const std::int32_t half_width = half_of(bounds.view_width);
    const std::int32_t half_height = half_of(bounds.view_height);
    const std::int32_t left = wrapping_add(half_width, bounds.map_left.raw());
    const std::int32_t right = wrapping_sub(bounds.map_right.raw(), half_width);
    const std::int32_t top = wrapping_add(half_height, bounds.map_top.raw());
    const std::int32_t bottom = wrapping_sub(bounds.floor.raw(), half_height);
    std::int32_t x = point.x.raw();
    std::int32_t y = point.y.raw();
    if (x < left) {
        x = left;
    } else if (x > right) {
        x = right;
    }

    if (y < top) {
        y = top;
    } else if (y > bottom) {
        y = bottom;
    }

    point = {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)};
}

std::optional<FocusBox> CameraView::pick(const FocusRecords& focus) {
    if (level_ < 0 || wrapping_sub(focus.frame, stamp_) >= LEVEL_LAPSE) {
        stamp_ = focus.frame;
        level_ = LAST_REASON;
    }

    for (std::int32_t reason = 0; reason <= level_ && reason <= LAST_REASON; ++reason) {
        if (const auto& box = focus.by_reason.at(static_cast<std::size_t>(reason))) {
            stamp_ = focus.frame;
            level_ = reason;
            return box;
        }
    }

    return std::nullopt;
}

void CameraView::tick(const FocusRecords& focus, std::int32_t view_width, std::int32_t view_height, bool free_look) {
    if (!free_look && hold_ <= 0) {
        if (focus.set) {
            const FocusBox& box = *focus.set;
            target_ = {.x = Fixed::from_raw(middle(box.left.raw(), box.right.raw())),
                       .y = Fixed::from_raw(middle(box.top.raw(), box.bottom.raw()))};
            fit_camera_box(target_, view_width / 2, view_height / 2, box);
        } else if (const auto box = pick(focus)) {
            fit_camera_box(target_, view_width / 2, view_height / 2, *box);
        }

        if (hold_ < 0) {
            ++hold_;
        }
    } else if (hold_ > 0) {
        --hold_;
    }

    if (hold_ <= 0 && last_hold_ <= 0) {
        static_cast<void>(advance_camera(ticked_, last_target_, TICK_WEIGHT));
    }

    last_hold_ = hold_;
    last_target_ = target_;
}

void CameraView::pan(std::int32_t dx, std::int32_t dy) {
    target_.x = panned(target_.x, dx);
    target_.y = panned(target_.y, dy);
    hold_ = PAN_HOLD;
}

void CameraView::ease(std::int32_t weight, bool stepping) {
    if (hold_ <= 0 && !stepping) {
        return;
    }

    static_cast<void>(advance_camera(shown_, target_, weight));
    ticked_ = shown_;
}

CameraPoint CameraView::frame(std::int32_t drawn_part, const CameraBounds& bounds) {
    clamp_camera(target_, bounds);
    clamp_camera(ticked_, bounds);
    clamp_camera(shown_, bounds);
    shown_ = ticked_;
    static_cast<void>(advance_camera(shown_, target_, drawn_part_weight(drawn_part)));
    return shown_;
}

}  // namespace wh::renderer::match_view
