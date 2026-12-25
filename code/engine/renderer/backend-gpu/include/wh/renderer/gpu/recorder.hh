// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::Recorder -- the display driver's raster for the GPU
// backend: each pixel write becomes an op (ops.hh) instead of pixels, with the
// same clipping, the same faults and the same answers as the CPU backend's
// SurfaceRaster. A picture an op reads is copied when it is new or its bytes
// changed since it was last read (the masked sprites' buffer changes between
// two draws of one frame), so a frame's ops read what the driver read. A
// picture stays on the GPU a while unread, so an animation's frames and the
// HUD's pictures are uploaded once, not each time they come back.
#pragma once

#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <tuple>
#include <vector>

namespace wh::renderer::gpu {

class Recorder final : public Raster {
public:
    // A target of `width` by `height` pixels, clipped to itself.
    Recorder(std::int32_t width, std::int32_t height);

    [[nodiscard]] const ClipRect& clip() const override { return clip_; }

    void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) override;

    [[nodiscard]] std::int32_t width() const override { return width_; }

    [[nodiscard]] std::int32_t height() const override { return height_; }

    void set_clip(const ClipRect& clip) override { clip_ = clip; }

    void fill(const ClipRect& area, std::int32_t colour) override;

    // Mode 5 never writes and, unlike blit_rect, never faults: whether it
    // reads past its picture depends on the target's pixels, which the
    // recorder does not have. The display driver never asks for it.
    [[nodiscard]] std::expected<void, BlitFault> blit(const BlitRequest& request) override;

    void dither(const BlitRequest& request, std::uint32_t parity) override;

    [[nodiscard]] bool blit_surface(const SurfaceBlit& request) override;

    // The next pixel starts an op of its own, whose index this is: how many
    // ops the frame has so far. So the ops from here on are told apart from
    // those before, and a caller knows where a part of the frame starts.
    [[nodiscard]] std::size_t start_op();

    // The ops since the last take, the textures they read that the GPU does
    // not have yet, and the textures nothing reads any more: versions
    // replaced, and pictures no frame read for KEPT_FRAMES takes. Every take
    // must reach the GPU: the next frame counts on it holding these textures.
    [[nodiscard]] FrameOps take();

    // A target of `width` by `height` from now on, clipped to itself, on a
    // GPU that keeps the textures it holds (gpu::GPURenderer::resize): the
    // recorder still knows them, and sends none again.
    void resize(std::int32_t width, std::int32_t height);

    // After a take the GPU never drew, or for a GPU that lost its textures:
    // the next frame retires every texture and uploads again each picture it
    // reads.
    void forget();

    // Drops every texture id this recorder holds or has queued for retirement
    // and returns them, for handing to another recorder on the same GPU cache.
    [[nodiscard]] std::vector<TextureId> release_ids();

    // Retires `ids` on the GPU at the next take and advances the next texture
    // id past them, so a picture uploaded in that frame never shares an id
    // with one being retired.
    void retire_ids(std::span<const TextureId> ids);

private:
    // Five seconds of frames at the game's 50 a second.
    static constexpr std::int32_t KEPT_FRAMES = 250;

    // The texture holding the picture's bytes now.
    [[nodiscard]] TextureId texture(const ImageView& picture);

    // A picture is known by where its bytes are and by its shape.
    using Key = std::tuple<const std::uint8_t*, std::size_t, std::int32_t, std::int32_t, std::int32_t>;

    struct Known {
        TextureId id{};
        std::vector<std::uint8_t> bytes;
        bool read = false;        // in the frame being recorded
        std::int32_t unread = 0;  // takes since a frame read it
    };

    std::int32_t width_;
    std::int32_t height_;
    ClipRect clip_;
    std::map<Key, Known> known_;
    std::uint32_t next_id_ = 1;
    FrameOps frame_;
    // The last op takes no more pixels (start_op).
    bool op_started_ = false;
};

}  // namespace wh::renderer::gpu
