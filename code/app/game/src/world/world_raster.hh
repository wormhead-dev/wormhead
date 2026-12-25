// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace wh::game {

// What a world's display draws on: the SDL backend's recorder, or the CPU
// backend's raster on a surface of the world's size. The display keeps what
// it holds when the backend or the size changes between two frames.
class WorldRaster final : public renderer::Raster {
public:
    WorldRaster(DrawBackend backend, std::int32_t width, std::int32_t height);

    // The display points at it.
    WorldRaster(const WorldRaster&) = delete;
    WorldRaster& operator=(const WorldRaster&) = delete;
    WorldRaster(WorldRaster&&) = delete;
    WorldRaster& operator=(WorldRaster&&) = delete;
    ~WorldRaster() override = default;

    [[nodiscard]] const renderer::ClipRect& clip() const override { return active().clip(); }

    void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) override { active().put_pixel(x, y, colour); }

    [[nodiscard]] std::int32_t width() const override { return active().width(); }

    [[nodiscard]] std::int32_t height() const override { return active().height(); }

    void set_clip(const renderer::ClipRect& clip) override { active().set_clip(clip); }

    void fill(const renderer::ClipRect& area, std::int32_t colour) override { active().fill(area, colour); }

    [[nodiscard]] std::expected<void, renderer::BlitFault> blit(const renderer::BlitRequest& request) override {
        return active().blit(request);
    }

    void dither(const renderer::BlitRequest& request, std::uint32_t parity) override {
        active().dither(request, parity);
    }

    [[nodiscard]] bool blit_surface(const renderer::SurfaceBlit& request) override {
        return active().blit_surface(request);
    }

    // Drawn by `backend` on a target `width` by `height` from the next frame
    // on, made new: a new recorder knows no picture the GPU holds, so it
    // sends each again, and a new surface is all 0.
    void reset(DrawBackend backend, std::int32_t width, std::int32_t height);

    // A target `width` by `height` from the next frame on, clipped to
    // itself: the recorder's for a GPU target resized in place, which keeps
    // the pictures it holds (Recorder::resize), or the CPU's surface, kept
    // when it is that size and otherwise made new, all 0.
    void resize(std::int32_t width, std::int32_t height);

    // The next frame is for a GPU that holds none of the pictures: after a
    // frame that never reached it. The CPU's surface needs no GPU.
    void forget();

    // Drops every texture id the recorder holds or queued for retirement (empty
    // on the CPU, which holds none).
    [[nodiscard]] std::vector<renderer::gpu::TextureId> release_ids();

    // Retires `ids` on the recorder at the next take and advances its next
    // texture id past them (a no-op on the CPU).
    void retire_ids(std::span<const renderer::gpu::TextureId> ids);

    // Where the next op starts in the frame's ops (Recorder::start_op), for
    // a part of the frame that starts there; none on the CPU, whose pixels
    // keep no ops.
    [[nodiscard]] std::optional<std::size_t> start_op();

    [[nodiscard]] DrawBackend backend() const {
        return std::holds_alternative<CPUTarget>(target_) ? DrawBackend::CPU : DrawBackend::SDL;
    }

    // The frame drawn since the last: the recorder's ops, which must reach
    // the GPU, or the surface.
    [[nodiscard]] WorldPixels take();

private:
    // The CPU's surface, and its raster drawing on it.
    struct CPUTarget {
        CPUTarget(std::int32_t width, std::int32_t height) : surface(width, height), raster(surface) {}

        // The raster points at the surface.
        CPUTarget(const CPUTarget&) = delete;
        CPUTarget& operator=(const CPUTarget&) = delete;
        CPUTarget(CPUTarget&&) = delete;
        CPUTarget& operator=(CPUTarget&&) = delete;
        ~CPUTarget() = default;

        renderer::IndexedSurface surface;
        renderer::cpu::SurfaceRaster raster;
    };

    using Target = std::variant<renderer::gpu::Recorder, CPUTarget>;

    // A target for `backend` `width` by `height`, made in place.
    [[nodiscard]] static Target made(DrawBackend backend, std::int32_t width, std::int32_t height);

    [[nodiscard]] renderer::Raster& active();
    [[nodiscard]] const renderer::Raster& active() const;

    Target target_;
};

}  // namespace wh::game
