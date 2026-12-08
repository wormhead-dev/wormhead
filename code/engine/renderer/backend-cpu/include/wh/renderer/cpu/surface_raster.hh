// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::cpu::SurfaceRaster -- the display driver's pixel writes
// (Raster) made at once on an 8-bit IndexedSurface, as WA.exe makes them on
// its back buffer.
#pragma once

#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer::cpu {

// The writes made at once on a surface the caller keeps alive.
class SurfaceRaster final : public Raster {
public:
    explicit SurfaceRaster(IndexedSurface& surface) : surface_(&surface) {}

    [[nodiscard]] const ClipRect& clip() const override { return surface_->clip(); }

    void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) override { surface_->put_pixel(x, y, colour); }

    [[nodiscard]] std::int32_t width() const override { return surface_->width(); }

    [[nodiscard]] std::int32_t height() const override { return surface_->height(); }

    void set_clip(const ClipRect& clip) override { surface_->set_clip(clip); }

    void fill(const ClipRect& area, std::int32_t colour) override;

    [[nodiscard]] std::expected<void, BlitFault> blit(const BlitRequest& request) override {
        return blit_rect(*surface_, request);
    }

    void dither(const BlitRequest& request, std::uint32_t parity) override;
    [[nodiscard]] bool blit_surface(const SurfaceBlit& request) override;

private:
    IndexedSurface* surface_;
};

}  // namespace wh::renderer::cpu
