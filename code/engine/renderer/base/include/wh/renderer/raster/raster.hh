// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::Raster -- the pixel writes the display driver (DisplayDriver)
// makes on its back buffer, apart from the driver's decisions: which picture,
// where, turned how, through which table. The CPU backend makes them at once
// on an IndexedSurface, as WA.exe does; another backend can record them.
#pragma once

#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/lines.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer {

// A draw from a device surface, keyed on index 0 or copied.
struct SurfaceBlit {
    ImageView source{};
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool keyed = true;
};

class Raster : public PixelTarget {
public:
    [[nodiscard]] virtual std::int32_t width() const = 0;
    [[nodiscard]] virtual std::int32_t height() const = 0;
    virtual void set_clip(const ClipRect& clip) = 0;
    // Every row of `area`, which the caller has clipped, set to the colour's
    // low byte.
    virtual void fill(const ClipRect& area, std::int32_t colour) = 0;
    // The picture blit on the back buffer.
    [[nodiscard]] virtual std::expected<void, BlitFault> blit(const BlitRequest& request) = 0;
    // The dithered blit's pixels: those of the request's rectangle whose x ^ y
    // ^ `parity` has bit 0 set (the parity is the frame toggle and the even or
    // odd flag), from the picture's pixel at the same place when it lies inside
    // the picture and is not 0.
    virtual void dither(const BlitRequest& request, std::uint32_t parity) = 0;
    // The rectangle clipped to the clip rectangle, keyed or copied. False
    // when a pixel it reads lies outside the source's bytes.
    [[nodiscard]] virtual bool blit_surface(const SurfaceBlit& request) = 0;
};

// The writes made on `first`, and each made again on `copy` (another
// backend's recorder beside the CPU backend): `first` answers every question
// and every fault.
class TeeRaster final : public Raster {
public:
    TeeRaster(Raster& first, Raster& copy) : first_(&first), copy_(&copy) {}

    [[nodiscard]] const ClipRect& clip() const override { return first_->clip(); }

    void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) override {
        first_->put_pixel(x, y, colour);
        copy_->put_pixel(x, y, colour);
    }

    [[nodiscard]] std::int32_t width() const override { return first_->width(); }

    [[nodiscard]] std::int32_t height() const override { return first_->height(); }

    void set_clip(const ClipRect& clip) override {
        first_->set_clip(clip);
        copy_->set_clip(clip);
    }

    void fill(const ClipRect& area, std::int32_t colour) override {
        first_->fill(area, colour);
        copy_->fill(area, colour);
    }

    [[nodiscard]] std::expected<void, BlitFault> blit(const BlitRequest& request) override {
        const auto done = first_->blit(request);
        // The copy faults as the first does (the recorder's promise).
        [[maybe_unused]] const auto copied = copy_->blit(request);
        return done;
    }

    void dither(const BlitRequest& request, std::uint32_t parity) override {
        first_->dither(request, parity);
        copy_->dither(request, parity);
    }

    [[nodiscard]] bool blit_surface(const SurfaceBlit& request) override {
        const bool done = first_->blit_surface(request);
        static_cast<void>(copy_->blit_surface(request));
        return done;
    }

private:
    Raster* first_;
    Raster* copy_;
};

}  // namespace wh::renderer
