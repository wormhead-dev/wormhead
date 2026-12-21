// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::DisplayDriver -- WA.exe's display driver in its software path:
// the drain's calls decided exactly as WA.exe decides them (sprite flags and
// phases, where a frame lands and how it turns, the tiling, the sky strips, the
// landscape's cells, the masked sprites' buffer and every fault) and drawn
// through a Raster. Driver state between calls is the view centre, the clip
// rectangle (the raster's), the masked sprites' buffer, the sky strips and the
// landscape's cells.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

namespace wh::renderer {

enum class RasterError {
    // A fill whose right edge lies left of its left edge, at least a row
    // high: the game crashes there.
    INVERTED_FILL,
    // A line coordinate near the ends of the 32-bit range made a division
    // fault.
    LINE_DIVIDE_FAULT,
    // A two-colour line run whose end wrapped before its start: WA.exe would
    // count through 2^32 columns.
    LINE_RUNAWAY,
    // A sprite number past the driver's tables (WA.exe reads past them).
    SPRITE_ID_OUT_OF_RANGE,
    // A phase that chose a frame the sprite does not have.
    SPRITE_FRAME_MISSING,
    // A picture the call names that the image set does not have.
    UNKNOWN_IMAGE,
    // A blit that read past its picture's rows.
    BLIT_SOURCE_OUTSIDE,
    // A tiled draw whose tile is not wider than 0: WA.exe never leaves its
    // loop.
    TILE_RUNAWAY,
    // A landscape region of negative size: WA.exe asks for a cell table of
    // negative length.
    NEGATIVE_LANDSCAPE,
    // Sky strips uploaded again from a picture of another height: a strip
    // gets no rows (the game's row count wraps through 2^32) or more rows
    // than it has (the game may crash).
    SKY_UPLOAD_MISMATCH,
};

class DisplayDriver {
public:
    // The view centre at the origin, drawing on `raster` from the sprites
    // and pictures it is given (all three outlive it).
    DisplayDriver(Raster& raster, const SpriteSource& sprites, const ImageSource& images);

    // The two blend tables and the palette row of the first one that recolours
    // masked sprites, as the driver builds them.
    void set_blend_tables(const BlendTable& gamma, const BlendTable& linear, std::uint8_t mask_row);

    // The frame toggle (flipped every frame), whose bit 0 shifts the dithered
    // blits' checkerboard.
    void set_frame_toggle(std::uint32_t toggle) { frame_toggle_ = toggle; }

    // Whole pixels of 16.16 values.
    void set_view_centre(math::Fixed x, math::Fixed y);

    // Whole pixels of 16.16 values, the left and top raised to 0, the right and
    // bottom lowered to the buffer's size.
    void set_clip_rect(math::Fixed left, math::Fixed top, math::Fixed right, math::Fixed bottom);

    // Executes one driver call on the raster.
    [[nodiscard]] std::expected<void, RasterError> draw(const driver::Call& call);

    // The driver's region save with grid 1: the landscape's cells for a `width`
    // by `height` region, every pixel 0, replacing any before. WA.exe then
    // restores the whole region (restore_landscape).
    [[nodiscard]] std::expected<void, RasterError> build_landscape(std::int32_t width, std::int32_t height);

    // The driver's region restore with grid 1: every cell the area touches
    // (corners in pixels, either order, the right and bottom ones included)
    // copies its part of the landscape. Nothing before build_landscape.
    [[nodiscard]] std::expected<void, RasterError> restore_landscape(const ClipRect& area, const ImageView& landscape);

    // The clipped area of the landscape's cells restore_landscape refreshes
    // for `area`, or nothing when it would refresh none.
    [[nodiscard]] std::optional<ClipRect> restored_landscape_area(const ClipRect& area) const;

    // The device came back: the sky strips upload their picture again on the
    // next sky draw.
    void device_restored() { sky_uploaded_ = false; }

private:
    [[nodiscard]] std::expected<void, RasterError> fill(const driver::FillRect& call);
    [[nodiscard]] std::expected<void, RasterError> draw_sprite(const driver::DrawSprite& call);
    [[nodiscard]] std::expected<void, RasterError> draw_image(const driver::DrawImage& call);

    struct SpriteDraw;
    [[nodiscard]] std::expected<void, RasterError> draw_static_sprite(std::uint32_t id, const SpriteDraw& draw);
    [[nodiscard]] std::expected<void, RasterError> draw_device_sprite(std::uint32_t id, const SpriteDraw& draw);
    [[nodiscard]] std::expected<void, RasterError> blit(const BlitRequest& request);
    [[nodiscard]] std::expected<void, RasterError> blit_tiled(BlitRequest request);
    [[nodiscard]] std::expected<void, RasterError> draw_sky(const driver::BlitTiledBackground& call);
    [[nodiscard]] std::expected<void, RasterError> upload_sky(const ImageView& picture);
    [[nodiscard]] std::expected<void, RasterError> draw_landscape(const driver::BlitLandscape& call);

    Raster& raster_;
    const SpriteSource& sprites_;
    const ImageSource& images_;
    std::int32_t centre_x_ = 0;
    std::int32_t centre_y_ = 0;
    std::array<BlendTable, 2> tables_{};
    std::uint8_t mask_row_ = 0;
    std::uint32_t frame_toggle_ = 0;
    // The 128 x 128 buffer masked sprites are copied into and recoloured in; it
    // keeps what was drawn in it.
    IndexedSurface mask_;
    // The sky picture in strips 64 wide and at most 1024 high, made by the
    // first sky draw and filled from its picture; Whether they hold it.
    std::vector<IndexedImage> sky_strips_;
    bool sky_uploaded_ = false;

    // The landscape's cells.
    struct LandscapeCells {
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::int32_t cell_width = 0;
        std::int32_t cell_height = 0;
        std::int32_t columns = 0;
        std::int32_t rows = 0;
        std::vector<IndexedImage> cells;  // row by row
    };

    std::optional<LandscapeCells> landscape_;
};

}  // namespace wh::renderer
