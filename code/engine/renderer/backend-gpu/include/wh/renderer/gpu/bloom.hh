// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu bloom -- the effect worked out on a coarse grid over the
// target: what of the world is brighter than a threshold is summed into
// cells, the cells are blurred, and each world pixel takes the blurred glow
// between the centres of the cells around it. Integer throughout: the
// device's passes equal bloom_source(), blurred(), grid_at() and bloom()
// exactly. The CPU renderer never runs it.
#pragma once

#include <wh/renderer/frame/indexed_frame.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace wh::renderer::gpu {

struct LayerPlanes;

// A grid of colours over a target: `columns` by `rows` cells, each `cell`
// pixels square, the first with its top left on the target's (0, 0); each
// cell's red, green and blue in turn, row by row. The channels are 32-bit so
// lighting brighter than full white cannot overflow the sums.
struct GlowGrid {
    std::int32_t cell = 1;
    std::int32_t columns = 0;
    std::int32_t rows = 0;
    std::vector<std::uint32_t> channels{};
};

// The cells a `width` by `height` target needs at `cell` pixels a cell: its
// sides over the cell, rounded up. None for a non-positive side or cell.
[[nodiscard]] std::int32_t grid_cells(std::int32_t pixels, std::int32_t cell);

// Where a pixel's centre is between the cells' centres along one axis, in
// 256ths of a cell: the cell before it (held in the grid's `count` cells)
// and the one after (also held), and how far on toward the second. The
// cells are `cell` pixels wide (above 0), the first starting on pixel
// `origin`; a non-positive count or cell gives no cells.
struct Between {
    std::int32_t first = 0;
    std::int32_t second = 0;
    std::uint32_t on = 0;
    friend bool operator==(const Between&, const Between&) = default;
};

[[nodiscard]] Between between(std::int32_t pixel, std::int32_t origin, std::int32_t cell, std::int32_t count);

// The grid blurred `radius` cells each way (0..MOST_GLOW_RADIUS). It is two
// separable passes, first along the rows and then down the columns: each
// pass sums the cells around it weighed radius + 1 - steps away, divides by
// (radius + 1)^2 (whole) and truncates, and the next pass reads those
// results. Cells past the grid's edge count as none.
inline constexpr std::int32_t MOST_GLOW_RADIUS = 16;
[[nodiscard]] GlowGrid blurred(const GlowGrid& grid, std::int32_t radius);

// The grid's colour at the target's pixel (x, y): the four cells whose
// centres are around the pixel's centre (between(), the grid starting on
// pixel 0), weighed by its place between them, in whole channels. None with
// no cells.
[[nodiscard]] std::array<std::uint32_t, 3> grid_at(const GlowGrid& grid, std::int32_t x, std::int32_t y);

// How the bloom glows: what of a pixel is brighter than `threshold` (luma,
// 0..MOST_BLOOM_THRESHOLD), on a grid of `cell` pixels
// (1..MOST_BLOOM_CELL), blurred `radius` cells each way
// (0..MOST_GLOW_RADIUS), added back at `strength` 256ths
// (0..MOST_BLOOM_STRENGTH).
struct Bloom {
    std::uint32_t threshold = 200;
    std::int32_t cell = 4;
    std::int32_t radius = 3;
    std::uint32_t strength = 224;

    friend bool operator==(const Bloom&, const Bloom&) = default;
};

inline constexpr std::int32_t MOST_BLOOM_CELL = 16;
inline constexpr std::uint32_t MOST_BLOOM_THRESHOLD = 254;
inline constexpr std::uint32_t MOST_BLOOM_STRENGTH = 512;

// The bright part of the image's world pixels on the bloom's grid: each
// world pixel (in_world()) with luma y = (77 red + 150 green + 29 blue) / 256
// and t the threshold gives c * (y - t) / (255 - t) of each channel, truncated
// whole for each pixel and channel when y > t, and nothing otherwise; a cell
// is the sum of its pixels over cell * cell (whole). Empty when the planes
// are not the image's size.
[[nodiscard]] GlowGrid bloom_source(const RgbaImage& image, const LayerPlanes& planes, const Bloom& bloom);

// The image with the bloom: the bright part (bloom_source()) blurred
// (blurred()), and each channel c of a world pixel becoming min(255,
// c + g * strength / 256), g the blurred grid's (grid_at()). The rest is
// left as it is; with planes of another size the image is left as it is.
void bloom(RgbaImage& image, const LayerPlanes& planes, const Bloom& bloom);

}  // namespace wh::renderer::gpu
