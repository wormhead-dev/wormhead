// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::GPURenderer -- a frame's ops (wh-renderer-gpu's
// FrameOps) drawn by the GPU through SDL_GPU into an R8_UINT target of
// WA.exe's palette indices, by the rules its op raster draws them with on
// the CPU. Beside the indices it keeps the layer each pixel was drawn by,
// and whether the land or a thing in the world drew it this frame
// (layers.hh), for the presenter's drop shadow. It draws on the app's
// device, into the app's command buffers.
#pragma once

#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <string>

namespace wh::gpu {

class GPURenderer {
public:
    // The pipelines on `device`, which outlives the renderer, and a `width`
    // by `height` index target, all 0, with its layers all BACK.
    [[nodiscard]] static std::expected<GPURenderer, std::string> create(const wh::sdl::GpuDevice& device,
                                                                        std::int32_t width, std::int32_t height);

    // The index target `width` by `height` from now on, all 0 with its
    // layers all BACK, on the `device` the renderer was made on; the
    // textures the renderer holds stay, so a recorder that keeps its own
    // sends none again. A size no target can be made at leaves the renderer
    // as it was, and says why.
    [[nodiscard]] std::expected<void, std::string> resize(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                          std::int32_t height);

    // The frame's textures uploaded, its ops drawn in order over what the
    // target holds, then the textures it retires let go, all recorded into
    // `commands`. A frame with an op that reads a texture the renderer
    // neither holds nor gets in the frame is refused before anything is
    // recorded. After a draw that fails the renderer holds no texture: the
    // recorder must forget its own (Recorder::forget) before the next frame.
    // `layers` says which layer each op draws, in the order of the ops; no
    // pixel is cast before the frame's first op.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::renderer::gpu::FrameOps& frame,
                                                        std::span<const wh::renderer::gpu::LayerMark> layers = {});

    // The index target, R8_UINT, for a pass that reads it or a copy.
    [[nodiscard]] SDL_GPUTexture* indices() const { return target_.get(); }

    // Beside each index, the layer that drew it (Layer's values), R8_UINT.
    [[nodiscard]] SDL_GPUTexture* layers() const { return layers_.get(); }

    // Beside each index, 1 where a caster drew it this frame, else 0,
    // R8_UINT.
    [[nodiscard]] SDL_GPUTexture* casts() const { return casts_.get(); }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

private:
    // A texture the ops read, its bytes in a storage buffer padded with 0s to
    // whole words, and its stride, width, height and size in bytes as the
    // blit shader takes them.
    struct Picture {
        wh::sdl::GPUBuffer bytes;
        std::array<std::int32_t, 4> shape{};
    };

    // An op's pipelines: one for the layers that cast no shadow, which
    // leaves the casts target as it is, and one for those that do.
    struct OpPipelines {
        wh::sdl::GPUPipeline plain;
        wh::sdl::GPUPipeline casting;

        [[nodiscard]] SDL_GPUGraphicsPipeline* drawing(wh::renderer::gpu::Layer layer) const {
            return wh::renderer::gpu::casts_shadow(layer) ? casting.get() : plain.get();
        }
    };

    GPURenderer(SDL_GPUDevice* device, std::int32_t width, std::int32_t height);

    // New targets `width` by `height`, cleared, in place of the old ones.
    [[nodiscard]] std::expected<void, std::string> make_targets(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                                std::int32_t height);

    [[nodiscard]] std::expected<void, std::string> record(SDL_GPUCommandBuffer* commands,
                                                          const wh::renderer::gpu::FrameOps& frame,
                                                          std::span<const wh::renderer::gpu::LayerMark> layers);

    [[nodiscard]] bool reads_held(const wh::renderer::gpu::FrameOps& frame) const;

    // The frame's pixels, every run's one after another, into
    // pixel_records_, and its new textures into pictures, through
    // transfer_ in one copy pass; the buffers grow to hold them.
    [[nodiscard]] std::expected<void, std::string> upload(SDL_GPUCommandBuffer* commands,
                                                          const wh::renderer::gpu::FrameOps& frame);

    // A render pass that draws over what the targets hold; a frame's
    // `first` pass clears the casts.
    [[nodiscard]] wh::sdl::RenderPass begin_pass(SDL_GPUCommandBuffer* commands, bool first) const;

    // The target's `areas` copied into under_, for the blits that read what
    // they draw over.
    [[nodiscard]] std::expected<void, std::string> copy_under(SDL_GPUCommandBuffer* commands,
                                                              std::span<const renderer::ClipRect> areas);

    // The vertex uniforms of the quad over `area`, or of a run's pixels from
    // `first_pixel` on, drawing `layer`.
    void push_quad(SDL_GPUCommandBuffer* commands, const renderer::ClipRect& area, std::int32_t first_pixel,
                   wh::renderer::gpu::Layer layer) const;

    SDL_GPUDevice* device_;
    std::int32_t width_;
    std::int32_t height_;
    wh::sdl::GPUTexture target_;
    wh::sdl::GPUTexture layers_;
    wh::sdl::GPUTexture casts_;
    wh::sdl::GPUTexture under_;
    OpPipelines fill_pipelines_;
    OpPipelines pixel_pipelines_;
    OpPipelines blit_pipelines_;
    wh::sdl::GPUBuffer pixel_records_;
    std::uint32_t pixel_records_size_ = 0;
    wh::sdl::GPUTransferBuffer transfer_;
    std::uint32_t transfer_size_ = 0;
    std::map<wh::renderer::gpu::TextureId, Picture> pictures_;
};

}  // namespace wh::gpu
