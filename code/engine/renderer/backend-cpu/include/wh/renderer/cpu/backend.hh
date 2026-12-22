// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::cpu::Backend -- WA.exe's display driver (DisplayDriver)
// drawing on an 8-bit back buffer at once, exactly as WA.exe draws it, so its
// pixels are the ones WA.exe's frames are compared with.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <utility>

namespace wh::renderer::cpu {

class Backend {
public:
    // A back buffer of `width` by `height` pixels of index 0, the view centre
    // at its origin and the clip rectangle the whole buffer, drawing the
    // sprites and pictures it is given (both outlive it).
    Backend(std::int32_t width, std::int32_t height, const SpriteSource& sprites, const ImageSource& images);

    // The same on a back buffer the caller gives, which may draw on pixels
    // the caller owns (a game whose other code draws there too).
    Backend(IndexedSurface surface, const SpriteSource& sprites, const ImageSource& images);

    // The first, with every write also made on `copy` when one is given (the
    // recorder of another backend, to check its frames against these), which
    // outlives it.
    Backend(std::int32_t width, std::int32_t height, const SpriteSource& sprites, const ImageSource& images,
            Raster* copy);

    // The driver draws on the backend's own surface: it stays where it is.
    Backend(const Backend&) = delete;
    Backend(Backend&&) = delete;
    Backend& operator=(const Backend&) = delete;
    Backend& operator=(Backend&&) = delete;
    ~Backend() = default;

    void set_blend_tables(const BlendTable& gamma, const BlendTable& linear, std::uint8_t mask_row) {
        driver_.set_blend_tables(gamma, linear, mask_row);
    }

    void set_frame_toggle(std::uint32_t toggle) { driver_.set_frame_toggle(toggle); }

    void set_view_centre(math::Fixed x, math::Fixed y) { driver_.set_view_centre(x, y); }

    void set_clip_rect(math::Fixed left, math::Fixed top, math::Fixed right, math::Fixed bottom) {
        driver_.set_clip_rect(left, top, right, bottom);
    }

    [[nodiscard]] std::expected<void, RasterError> draw(const driver::Call& call) { return driver_.draw(call); }

    [[nodiscard]] std::expected<void, RasterError> build_landscape(std::int32_t width, std::int32_t height) {
        return driver_.build_landscape(width, height);
    }

    [[nodiscard]] std::expected<void, RasterError> restore_landscape(const ClipRect& area, const ImageView& landscape) {
        return driver_.restore_landscape(area, landscape);
    }

    [[nodiscard]] std::optional<ClipRect> restored_landscape_area(const ClipRect& area) const {
        return driver_.restored_landscape_area(area);
    }

    void device_restored() { driver_.device_restored(); }

    [[nodiscard]] const IndexedSurface& surface() const { return surface_; }

    // Draws on another back buffer from now on, clipped to itself; the view
    // centre and everything the driver keeps (sky strips, landscape cells,
    // the masked sprites' buffer) stay. For a game whose back buffer may move
    // when it is locked for a frame.
    void retarget(IndexedSurface surface) { surface_ = std::move(surface); }

private:
    Backend(IndexedSurface surface, const SpriteSource& sprites, const ImageSource& images, Raster* copy);

    IndexedSurface surface_;
    SurfaceRaster raster_{surface_};
    std::optional<TeeRaster> tee_;
    DisplayDriver driver_;
};

}  // namespace wh::renderer::cpu
