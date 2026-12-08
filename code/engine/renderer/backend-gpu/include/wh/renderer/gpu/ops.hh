// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu ops -- the display driver's pixel writes as the GPU draws
// them, in the order the driver made them: fills, single pixels (lines and
// dots, which the driver plots itself), blits that read a texture by WA.exe's
// blit rules, and dithers.
#pragma once

#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace wh::renderer::gpu {

// Every pixel of `area`, which lies inside the target, set to the colour.
struct Fill {
    ClipRect area{};
    std::uint8_t colour = 0;
};

struct Pixel {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint8_t colour = 0;
};

// Pixels inside the clip rectangle, in the order they were plotted.
struct Pixels {
    std::vector<Pixel> pixels{};
};

// Part of a texture drawn into `area` by `rule`, as BlitPlan reads it: the
// pixel at column i and row j of the area shows the texture's byte at origin +
// (step(read_x), step(read_y)). Only the first `written` pixels, row by row,
// are written: a blit that read past its picture stopped there. KEYED and
// GROUPED blend through `table` when there is one, a 256 by 256 texture of
// the blend table: the index drawn over destination d from source s is at
// column s of row d.
struct Blit {
    ClipRect area{};
    TextureId source{};
    std::int32_t origin_x = 0;
    std::int32_t origin_y = 0;
    BlitAxis read_x{};
    BlitAxis read_y{.from_rows = true, .backward = false};
    BlitRule rule = BlitRule::COPY;
    std::optional<TextureId> table{};
    std::int64_t written = 0;
};

// The pixels of `area` whose x ^ y ^ parity has bit 0 set, each from the
// texture's pixel at origin + (i, j) when that lies inside the texture's
// width, height and bytes and is not 0 (Raster::dither).
struct Dither {
    ClipRect area{};
    TextureId source{};
    std::int32_t origin_x = 0;
    std::int32_t origin_y = 0;
    std::uint32_t parity = 0;
};

using Op = std::variant<Fill, Pixels, Blit, Dither>;

}  // namespace wh::renderer::gpu
