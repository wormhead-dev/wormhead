// SPDX-License-Identifier: GPL-3.0-or-later
// The generator's cell grid and the masks from the art, with the
// generator's LCG.
#include <landgen/generator.hh>

#include <landgen/picture_ops.hh>

#include <cstddef>
#include <utility>

namespace wh::assets::landgen {

namespace {

constexpr std::int32_t CELL_PIXELS = 8;
constexpr std::int32_t FULL_CELL = CELL_PIXELS * CELL_PIXELS;

Cell cell_of(const Image& art, std::int32_t column, std::int32_t row) {
    std::int32_t set = 0;

    for (std::int32_t y = row * CELL_PIXELS; y < (row + 1) * CELL_PIXELS; ++y) {
        for (std::int32_t x = column * CELL_PIXELS; x < (column + 1) * CELL_PIXELS; ++x) {
            set += art.pixel(x, y) != 0 ? 1 : 0;
        }
    }

    if (set == 0) {
        return Cell::EMPTY;
    }

    return set == FULL_CELL ? Cell::SOLID : Cell::PARTIAL;
}

}  // namespace

std::uint32_t advance_random(Generator& generator) {
    generator.random = generator.random * 1664525u + 1013904223u;
    return generator.random;
}

void classify_cells(Generator& generator, std::int32_t row_begin, std::int32_t column_begin, std::int32_t column_end,
                    std::int32_t row_end) {
    for (std::int32_t row = row_begin; row < row_end; ++row) {
        for (std::int32_t column = column_begin; column < column_end; ++column) {
            set_pixel(generator.cells, column, row, std::to_underlying(cell_of(generator.art, column, row)));
        }
    }
}

void build_mask_from_art(const Generator& generator, Image& mask) {
    const std::int32_t packed_width = generator.width / CELL_PIXELS * CELL_PIXELS;

    for (std::int32_t y = 0; y < generator.height; ++y) {
        for (std::int32_t x = 0; x < packed_width; ++x) {
            set_pixel(mask, x, y, generator.art.pixel(x, y) != 0 ? 1 : 0);
        }
    }
}

}  // namespace wh::assets::landgen
