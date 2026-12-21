// SPDX-License-Identifier: GPL-3.0-or-later
// The display driver's scenery calls: the sky strips and the landscape's cells
// (saved, restored and drawn). Both keep device surfaces the driver draws from:
// a fresh surface is taken to hold index 0 everywhere.
#include <wh/math/wrapping.hh>
#include <wh/renderer/driver/display_driver.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace wh::renderer {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

// The sky strips: 64 pixels wide, at most 1024 rows each.
constexpr std::int32_t STRIP_WIDTH = 64;
constexpr std::int32_t STRIP_ROWS = 1024;
// A sky picture 8 wide is widened to 64 by repeating each row 8 times; one 64
// wide is copied without its index-0 pixels. Other widths leave the strips as
// they are.
constexpr std::int32_t NARROW_SKY_WIDTH = 8;
// The first and last strips that can be on screen are counted from 128 strips
// (0x20000 rows) above the sky's top.
constexpr std::int32_t STRIP_BIAS = 128;
constexpr std::int32_t STRIP_BIAS_ROWS = STRIP_BIAS * STRIP_ROWS;

// The landscape's cells: a thirtieth of the width and a twelfth of the height,
// down to a multiple of 8, within these bounds.
constexpr std::int32_t CELL_COLUMNS_WANTED = 30;
constexpr std::int32_t CELL_ROWS_WANTED = 12;
constexpr std::int32_t CELL_MULTIPLE = 8;
constexpr std::int32_t SMALLEST_CELL_WIDTH = 64;
constexpr std::int32_t SMALLEST_CELL_HEIGHT = 58;
constexpr std::int32_t LARGEST_CELL_SIDE = 1024;
// The landscape's cells are drawn from grid 1 only (the mode's low half),
// copying the cells instead of keying them when the mode's bit 20 is set.
constexpr std::uint32_t GRID_MASK = 0xFFFF;
constexpr std::uint32_t LANDSCAPE_GRID = 1;
constexpr std::uint32_t COPIED_CELLS = 0x100000;

std::int32_t cell_side(std::int32_t length, std::int32_t wanted, std::int32_t smallest) {
    const std::int32_t side = length / wanted;
    return std::clamp(side - (side % CELL_MULTIPLE), smallest, LARGEST_CELL_SIDE);
}

// The byte of (x, y) in rows `stride` apart; all three are not negative.
std::size_t offset(std::int32_t x, std::int32_t y, std::int32_t stride) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(stride)) + static_cast<std::size_t>(x);
}

IndexedImage blank(std::int32_t width, std::int32_t height) {
    return {.width = width,
            .height = height,
            .stride = width,
            .pixels = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))};
}

}  // namespace

// BlitTiledBackground: the strips are made from the first picture drawn and
// filled once; each draw then covers the buffer's width with them, 64 pixels
// apart from the call's x, from the call's y below the view centre.
std::expected<void, RasterError> DisplayDriver::draw_sky(const driver::BlitTiledBackground& call) {
    const std::optional<ImageView> found = images_.find(call.image);
    if (!found) {
        return std::unexpected(RasterError::UNKNOWN_IMAGE);
    }

    const ImageView& picture = *found;

    if (sky_strips_.empty()) {
        for (std::int32_t first = 0; first < picture.height; first += STRIP_ROWS) {
            sky_strips_.push_back(blank(STRIP_WIDTH, std::min(picture.height - first, STRIP_ROWS)));
        }

        sky_uploaded_ = false;
    }

    if (!sky_uploaded_) {
        if (const auto uploaded = upload_sky(picture); !uploaded) {
            return uploaded;
        }

        sky_uploaded_ = true;
    }

    std::int32_t left = call.x % STRIP_WIDTH;
    if (left > 0) {
        left -= STRIP_WIDTH;
    }

    const std::int32_t top = wrapping_add(call.y, centre_y_);
    const auto strips = static_cast<std::int32_t>(sky_strips_.size());
    const std::int32_t first = std::max(wrapping_sub(STRIP_BIAS_ROWS, top) / STRIP_ROWS - STRIP_BIAS, 0);
    const std::int32_t last = std::min(
        wrapping_add(wrapping_sub(raster_.height(), top), STRIP_BIAS_ROWS) / STRIP_ROWS - STRIP_BIAS, strips - 1);
    for (std::int32_t strip = first; strip <= last; ++strip) {
        const std::int32_t start = strip * STRIP_ROWS;
        const std::int32_t rows = std::min(start + STRIP_ROWS, picture.height) - start;

        for (std::int32_t x = left; x < raster_.width(); x += STRIP_WIDTH) {
            if (!raster_.blit_surface({.source = sky_strips_[static_cast<std::size_t>(strip)].view(),
                                       .x = x,
                                       .y = wrapping_add(top, start),
                                       .width = STRIP_WIDTH,
                                       .height = rows,
                                       .keyed = false})) {
                return std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE);
            }
        }
    }

    return {};
}

// Each strip takes its rows of the picture.
std::expected<void, RasterError> DisplayDriver::upload_sky(const ImageView& picture) {
    const bool narrow = picture.width == NARROW_SKY_WIDTH;
    if (!narrow && picture.width != STRIP_WIDTH) {
        return {};
    }

    for (std::size_t index = 0; index < sky_strips_.size(); ++index) {
        IndexedImage& strip = sky_strips_[index];
        const std::int32_t start = static_cast<std::int32_t>(index) * STRIP_ROWS;
        const std::int32_t rows = std::min(start + STRIP_ROWS, picture.height) - start;
        if (rows <= 0 || rows > strip.height) {
            return std::unexpected(RasterError::SKY_UPLOAD_MISMATCH);
        }

        for (std::int32_t row = 0; row < rows; ++row) {
            for (std::int32_t column = 0; column < STRIP_WIDTH; ++column) {
                // A narrow picture's rows follow each other 8 bytes apart
                // from the strip's first row, whatever its stride.
                const std::optional<std::uint8_t> pixel =
                    narrow ? picture.at((row * NARROW_SKY_WIDTH) + (column % NARROW_SKY_WIDTH), start)
                           : picture.at(column, start + row);
                if (!pixel) {
                    return std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE);
                }

                if (narrow || *pixel != 0) {
                    strip.pixels[offset(column, row, STRIP_WIDTH)] = *pixel;
                }
            }
        }
    }

    return {};
}

std::expected<void, RasterError> DisplayDriver::build_landscape(std::int32_t width, std::int32_t height) {
    if (width < 0 || height < 0) {
        return std::unexpected(RasterError::NEGATIVE_LANDSCAPE);
    }

    const std::int32_t cell_width = cell_side(width, CELL_COLUMNS_WANTED, SMALLEST_CELL_WIDTH);
    const std::int32_t cell_height = cell_side(height, CELL_ROWS_WANTED, SMALLEST_CELL_HEIGHT);
    const std::int32_t columns = ((width - 1) / cell_width) + 1;
    const std::int32_t rows = ((height - 1) / cell_height) + 1;
    LandscapeCells grid{
        .width = width,
        .height = height,
        .cell_width = cell_width,
        .cell_height = cell_height,
        .columns = columns,
        .rows = rows,
        .cells = std::vector<IndexedImage>(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows),
                                           blank(cell_width, cell_height))};
    landscape_ = std::move(grid);
    return {};
}

std::expected<void, RasterError> DisplayDriver::restore_landscape(const ClipRect& area, const ImageView& landscape) {
    if (!landscape_) {
        return {};
    }

    LandscapeCells& grid = *landscape_;
    const std::array<std::int32_t, 2> columns{area.left / grid.cell_width, area.right / grid.cell_width};
    const std::array<std::int32_t, 2> rows{area.top / grid.cell_height, area.bottom / grid.cell_height};
    const auto [first_column, last_column] = std::ranges::minmax(columns);
    const auto [first_row, last_row] = std::ranges::minmax(rows);

    for (std::int32_t row = std::max(first_row, 0); row <= std::min(last_row, grid.rows - 1); ++row) {
        for (std::int32_t column = std::max(first_column, 0); column <= std::min(last_column, grid.columns - 1);
             ++column) {
            IndexedImage& cell = grid.cells[offset(column, row, grid.columns)];
            const std::int32_t left = column * grid.cell_width;
            const std::int32_t top = row * grid.cell_height;
            const std::int32_t width = std::min(grid.cell_width, grid.width - left);
            const std::int32_t height = std::min(grid.cell_height, grid.height - top);

            // Row by row; a row that leaves the landscape's bytes is the fault.
            for (std::int32_t y = 0; y < height; ++y) {
                const auto source = landscape.row(left, top + y, width);
                if (!source) {
                    return std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE);
                }

                std::ranges::copy(*source,
                                  cell.pixels.begin() + static_cast<std::ptrdiff_t>(offset(0, y, grid.cell_width)));
            }
        }
    }

    return {};
}

std::optional<ClipRect> DisplayDriver::restored_landscape_area(const ClipRect& area) const {
    if (!landscape_) {
        return std::nullopt;
    }

    const LandscapeCells& grid = *landscape_;
    const std::array<std::int32_t, 2> columns{area.left / grid.cell_width, area.right / grid.cell_width};
    const std::array<std::int32_t, 2> rows{area.top / grid.cell_height, area.bottom / grid.cell_height};
    const auto [first_column, last_column] = std::ranges::minmax(columns);
    const auto [first_row, last_row] = std::ranges::minmax(rows);
    const std::int32_t left = std::max(first_column, 0) * grid.cell_width;
    const std::int32_t top = std::max(first_row, 0) * grid.cell_height;
    const std::int32_t right = std::min((std::min(last_column, grid.columns - 1) + 1) * grid.cell_width, grid.width);
    const std::int32_t bottom = std::min((std::min(last_row, grid.rows - 1) + 1) * grid.cell_height, grid.height);
    if (right <= left || bottom <= top) {
        return std::nullopt;
    }

    return ClipRect{.left = left, .top = top, .right = right, .bottom = bottom};
}

// The cells row by row down to `max_height`, from the call's position below and
// right of the view centre.
std::expected<void, RasterError> DisplayDriver::draw_landscape(const driver::BlitLandscape& call) {
    if (call.max_height <= 0 || (call.mode & GRID_MASK) != LANDSCAPE_GRID || !landscape_) {
        return {};
    }

    const LandscapeCells& grid = *landscape_;
    // The limit, kept to the landscape's height, ends the rows.
    const std::int32_t bottom = std::min(call.max_height, grid.height);
    const std::int32_t left = wrapping_add(call.x.whole(), centre_x_);
    const std::int32_t top = wrapping_add(call.y.whole(), centre_y_);
    std::size_t cell = 0;
    for (std::int32_t y = 0; y < bottom; y += grid.cell_height) {
        const std::int32_t rows = std::min(grid.cell_height, bottom - y);

        for (std::int32_t x = 0; x < grid.width; x += grid.cell_width) {
            // The cells are whole surfaces and the rectangle lies inside one.
            [[maybe_unused]] const bool inside =
                raster_.blit_surface({.source = grid.cells[cell].view(),
                                      .x = wrapping_add(left, x),
                                      .y = wrapping_add(top, y),
                                      .width = std::min(grid.cell_width, grid.width - x),
                                      .height = rows,
                                      .keyed = (call.mode & COPIED_CELLS) == 0});
            assert(inside);
            ++cell;
        }
    }

    return {};
}

}  // namespace wh::renderer
