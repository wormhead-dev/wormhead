// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's picture blit for 8-bit pictures: part of an image drawn into the
// back buffer's clip rectangle, turned by one of WA.exe's sixteen rotation ids,
// copied, colour-keyed or combined through a blend table.
#pragma once

#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>

namespace wh::renderer {

// A blend table: the index drawn for (destination, source), at
// [destination * 256 + source].
using BlendTable = std::array<std::uint8_t, 0x10000>;

enum class BlitFault {
    // The blit read a pixel past its image's rows, which the game draws as
    // whatever bytes follow the picture.
    SOURCE_OUTSIDE,
};

// The transform word: the rotation id in the high half (signed), the mode in
// the low half. Mode 0 copies, 1 skips index 0 (or combines through the
// table), 2 draws only over non-zero pixels, 3 only over zero ones, 4 clears
// where the image has a pixel, 5 and up draw nothing (5 reads the image under
// the surface's pixels, testing whether they touch).
struct BlitRequest {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    ImageView source;
    std::int32_t source_x = 0;
    std::int32_t source_y = 0;
    const BlendTable* table = nullptr;
    std::int32_t transform = 0;
};

[[nodiscard]] std::expected<void, BlitFault> blit_rect(IndexedSurface& surface, const BlitRequest& request);

// How the blit reads its picture along one of the clipped area's axes: from
// the area's columns or from its rows, forward or backward.
struct BlitAxis {
    bool from_rows = false;
    bool backward = false;

    friend constexpr bool operator==(const BlitAxis&, const BlitAxis&) = default;
};

// What a blit writes for a pixel of its picture. KEYED skips index 0, or
// combines through the table; GROUPED combines through the table in whole
// groups of four columns from the area's left (the last one to three
// columns keyed); OVER_OPAQUE and OVER_BACKGROUND draw only over a non-zero
// and a zero pixel; CLEAR writes 0 where the picture has a pixel.
enum class BlitRule : std::uint8_t {
    COPY,
    KEYED,
    GROUPED,
    OVER_OPAQUE,
    OVER_BACKGROUND,
    CLEAR,
};

// What blit_rect does with a request on a clip rectangle: the clipped area
// it writes, where its reading starts in the picture, and for each of the
// picture's axes which of the area's (column i, row j) it steps with: the
// pixel at (i, j) shows the picture's byte at origin + (step(read_x),
// step(read_y)), where a step is i or j, or counts down from the area's
// width or height less one. A blit that reads past its picture's bytes
// writes `written` of its pixels, counted row by row from the area's top
// left, before it stops; it may write fewer (a keyed blit skips index 0).
struct BlitPlan {
    ClipRect area{};
    std::int32_t origin_x = 0;
    std::int32_t origin_y = 0;
    BlitAxis read_x{};
    BlitAxis read_y{};
    BlitRule rule = BlitRule::COPY;
    // Pixels before the fault, when the blit reads past its picture.
    std::optional<std::int64_t> written;
};

// Nothing when the request writes nothing: no width or height, nothing
// inside the clip rectangle, a rectangle clipped inside out (a negative width
// or height; but a copy of negative width faults at its first row, written
// 0), or a mode that does not write (5 and up). Mode
// 5 tests whether the picture touches the surface's pixels and reads the
// picture only under them, so whether it faults depends on the surface: the
// display driver never asks for it.
[[nodiscard]] std::optional<BlitPlan> plan_blit(const ClipRect& clip, const BlitRequest& request);

}  // namespace wh::renderer
