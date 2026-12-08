// SPDX-License-Identifier: GPL-3.0-or-later
// The drain's three world-to-view projections. Each takes a world position
// in 16.16 and gives a view-relative position in 16.16. The scaled and the
// parallax ones first divide by the depth, which may refuse the record or
// fault; that division is depth_factor, and the rest takes its result.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/renderer/resolve/drain.hh>

#include <expected>
#include <optional>

namespace wh::renderer {

struct ViewPoint {
    math::Fixed x{};
    math::Fixed y{};

    friend constexpr bool operator==(const ViewPoint&, const ViewPoint&) = default;
};

// The depth factor of depth 0 (0x1000000 / 0x1000000), which every record a
// pusher puts at depth 0 is projected with.
inline constexpr math::Fixed DEPTH_ZERO_FACTOR = math::Fixed::from_int(1);

// The position minus the camera, both in whole pixels, saturated where the
// 32-bit difference wraps.
[[nodiscard]] ViewPoint project_to_view(const Camera& camera, math::Fixed x, math::Fixed y);

// The division the scaled and parallax projections start with: a 16.16 division
// of 0x1000000 by depth + 0x1000000, the sum wrapping in 32 bits. Nothing when
// the sum is not positive (WA.exe skips the record); the fault when the
// quotient does not fit in 32 bits, a sum of 1..512, which only a depth with a
// fraction can reach (the polylines' vertices and the sky strips keep theirs).
[[nodiscard]] std::expected<std::optional<math::Fixed>, DrainError> depth_factor(math::Fixed depth);

// depth_factor for a depth in whole pixels (every depth a pusher rounds): the
// sum is then 0 or at least 0x10000 away from it, so it cannot fault.
[[nodiscard]] std::optional<math::Fixed> whole_depth_factor(math::Fixed depth);

// The scaled projection after its division: project_to_view's difference
// multiplied by the factor, so a positive depth moves slower than the camera.
[[nodiscard]] ViewPoint project_scaled(const Camera& camera, math::Fixed x, math::Fixed y, math::Fixed factor);

// The parallax projection after its division: the position minus an origin
// placed between the anchor and the camera by the factor, saturated where the
// difference wraps. The position keeps its fraction; the camera does not.
[[nodiscard]] ViewPoint project_parallax(const Camera& camera, math::Fixed x, math::Fixed y, math::Fixed factor);

}  // namespace wh::renderer
