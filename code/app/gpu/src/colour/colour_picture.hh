// SPDX-License-Identifier: GPL-3.0-or-later
// The full-colour picture of a world the GPU drew, which the presenter shows
// in place of the palette's colours.
#pragma once

#include <colour/bloom_pass.hh>
#include <colour/colour_pass.hh>
#include <colour/effect_words.hh>
#include <colour/radiance_cascades.hh>

#include <wh/gpu/frame_effects.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// The full-colour picture of a GPU world: the renderer's index target is
// resolved into the integer game image with the style's drop shadow, lighting
// and particles; the radiance cascades light it in the style's place when a
// frame asks for global illumination; the bloom runs over it; and the image
// is placed on the screen. The passes are made the first time a picture needs
// them, so a presenter that never draws one asks the GPU for none. When one
// of them cannot be made, the picture is given up for good and
// fallback_reason() says why.
class ColourPicture {
public:
    // A picture for screens of `format`, on `device`, which outlives it.
    ColourPicture(SDL_GPUDevice* device, SDL_GPUTextureFormat format);

    // Why the picture was given up, none while it is drawn.
    [[nodiscard]] const std::optional<std::string>& fallback_reason() const { return error_; }

    // Why global illumination gave way to the style's lighting.
    [[nodiscard]] const std::optional<std::string>& global_illumination_fallback_reason() const {
        return cascades_.error();
    }

    // Records the picture of `renderer`'s target, with `effects`, over
    // `place` of `screen` into `commands`. False when the picture was given
    // up before a pass drew anything: the screen is as it was, and the
    // target is the caller's to show through the palette.
    [[nodiscard]] std::expected<bool, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette, const FrameEffects& effects);

private:
    friend struct testing::PresenterAccess;

    // The resolve and present passes and the empty buffer.
    [[nodiscard]] std::expected<void, std::string> ensure();
    // The game image is made again when it was another size.
    [[nodiscard]] std::expected<void, std::string> fit_image(std::int32_t width, std::int32_t height);
    // Releases everything and keeps `reason`.
    void give_up(std::string reason);

    SDL_GPUDevice* device_ = nullptr;
    // The screen format the present pass draws into.
    SDL_GPUTextureFormat format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::optional<std::string> error_;
    wh::sdl::GPUPipeline resolve_;
    wh::sdl::GPUPipeline present_;
    // The integer game image: R16G16B16A16_UINT, drawn and read as a storage
    // texture. It holds the resolved picture.
    wh::sdl::GPUTexture image_;
    std::int32_t image_width_ = 0;
    std::int32_t image_height_ = 0;
    TextureMaker make_texture_ = SDL_CreateGPUTexture;
    BufferMaker make_buffer_ = SDL_CreateGPUBuffer;
    // The resolve pass's light and particle storage buffers, and an empty
    // buffer bound when one has no records.
    wh::sdl::GPUBuffer empty_;
    EffectWords lights_;
    EffectWords particles_;
    BloomPass bloom_;
    RadianceCascades cascades_;
};

}  // namespace wh::gpu
