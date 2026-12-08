// SPDX-License-Identifier: GPL-3.0-or-later
// A world's frame as the tests read it: the ops the SDL backend drew, or the
// pixels the CPU drew.
#pragma once

#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <variant>

namespace wh::game::testing {

// `drawn`'s ops; a frame the CPU drew fails the test.
inline const renderer::gpu::FrameOps& ops_of(const WorldPixels& drawn) {
    const auto* ops = std::get_if<renderer::gpu::FrameOps>(&drawn);
    REQUIRE(ops != nullptr);
    return *ops;
}

inline renderer::gpu::FrameOps ops_of(WorldPixels&& drawn) {
    REQUIRE(std::holds_alternative<renderer::gpu::FrameOps>(drawn));
    return std::get<renderer::gpu::FrameOps>(std::move(drawn));
}

// The ops of `drawn`, a HUD's own picture's; none fails the test.
inline const renderer::gpu::FrameOps& ops_of(const std::optional<WorldPixels>& drawn) {
    REQUIRE(drawn.has_value());
    return ops_of(drawn.value());
}

// `drawn`'s pixels; a frame the SDL backend drew fails the test.
inline const renderer::IndexedSurface& pixels_of(const WorldPixels& drawn) {
    const auto* pixels = std::get_if<std::reference_wrapper<const renderer::IndexedSurface>>(&drawn);
    REQUIRE(pixels != nullptr);
    return *pixels;
}

// Whether the two hold the same pixels, of the same size.
inline bool same_pixels(const renderer::IndexedSurface& one, const renderer::IndexedSurface& other) {
    if (one.width() != other.width() || one.height() != other.height()) {
        return false;
    }

    const auto width = static_cast<std::size_t>(one.width());
    for (std::int32_t y = 0; y < one.height(); ++y) {
        const auto row = [&](const renderer::IndexedSurface& surface) {
            return surface.pixels().subspan(static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.stride()),
                                            width);
        };
        if (!std::ranges::equal(row(one), row(other))) {
            return false;
        }
    }

    return true;
}

}  // namespace wh::game::testing
