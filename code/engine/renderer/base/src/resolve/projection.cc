// SPDX-License-Identifier: GPL-3.0-or-later
#include <resolve/projection.hh>

#include <wh/math/wrapping.hh>

#include <cassert>
#include <cstdint>
#include <limits>
#include <optional>

namespace wh::renderer {

namespace {

using math::Fixed;

constexpr std::int32_t DEPTH_BIAS = 0x1000000;
constexpr std::uint32_t WHOLE_PIXELS_MASK = 0xFFFF0000;
constexpr std::int32_t MOST_NEGATIVE = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t MOST_POSITIVE = std::numeric_limits<std::int32_t>::max();

std::int32_t whole_pixels(Fixed value) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(value.raw()) & WHOLE_PIXELS_MASK);
}

// position - origin, pinned to the end of the range when the operands' signs
// say the 32-bit subtraction wrapped.
std::int32_t saturating_difference(std::int32_t position, std::int32_t origin) {
    const std::int32_t difference = math::wrapping_sub(position, origin);

    if (position < 0) {
        if (origin > 0 && difference > 0) {
            return MOST_NEGATIVE;
        }
    } else if (origin < 0 && difference < 0) {
        return MOST_POSITIVE;
    }

    return difference;
}

std::int32_t view_difference(Fixed position, Fixed camera) {
    return saturating_difference(whole_pixels(position), whole_pixels(camera));
}

}  // namespace

ViewPoint project_to_view(const Camera& camera, Fixed x, Fixed y) {
    return {Fixed::from_raw(view_difference(x, camera.x)), Fixed::from_raw(view_difference(y, camera.y))};
}

std::expected<std::optional<Fixed>, DrainError> depth_factor(Fixed depth) {
    const std::int32_t denominator = math::wrapping_add(depth.raw(), DEPTH_BIAS);
    if (denominator <= 0) {
        return std::nullopt;
    }

    const std::optional<std::int32_t> factor = math::fixed_divide(DEPTH_BIAS, denominator);
    if (!factor) {
        return std::unexpected(DrainError::DEPTH_DIVIDE_FAULT);
    }

    return Fixed::from_raw(*factor);
}

std::optional<Fixed> whole_depth_factor(Fixed depth) {
    assert(whole_pixels(depth) == depth.raw());
    return depth_factor(depth).value_or(std::nullopt);
}

ViewPoint project_scaled(const Camera& camera, Fixed x, Fixed y, Fixed factor) {
    const ViewPoint difference = project_to_view(camera, x, y);
    return {factor * difference.x, factor * difference.y};
}

ViewPoint project_parallax(const Camera& camera, Fixed x, Fixed y, Fixed factor) {
    const auto origin = [&](Fixed view, Fixed anchor) {
        return ((Fixed::from_raw(whole_pixels(view)) - anchor) * factor) + anchor;
    };
    return {Fixed::from_raw(saturating_difference(x.raw(), origin(camera.x, camera.anchor_x).raw())),
            Fixed::from_raw(saturating_difference(y.raw(), origin(camera.y, camera.anchor_y).raw()))};
}

}  // namespace wh::renderer
