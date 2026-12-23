// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Presenter -- the GPU renderer's index target, or a CPU
// picture's, shown in colour, as WA.exe's display driver shows its back
// buffer: each pixel of a placed rectangle of the screen takes the palette's
// colour of the index under it, nearest, so the frame may be shown at any
// size. The GPU world picture is first resolved into an integer full-colour
// game image with the drop shadow, lighting and particles. Bloom runs over
// that image before it is shown. The CPU picture and the HUD's clear picture
// keep the direct palette path.
#pragma once

#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// What a GPU world picture is drawn with: the style's effects and the
// per-frame inputs they read (the lights and particles in the target's
// pixels). The inputs are borrowed and outlive the draw.
// The radiance cascades' cascades: the nearest covers [0, 4) pixels, each
// further one four times the interval and twice the probe spacing.
inline constexpr std::int32_t RADIANCE_CASCADES = 5;

struct FrameEffects {
    renderer::gpu::Style style{};
    const renderer::gpu::EffectInputs* inputs = nullptr;
    // The radiance cascades replace the style's lighting when on. Their
    // ambient light comes from `style.lighting` when it is present and from
    // `global_lighting` otherwise; their background base share is at least
    // 192/256, rising to 320/256 for exposed backdrop, and their channel
    // ceiling is fixed at 768, regardless of the selected lighting's `most`.
    // Their sky light reads the map-anchored
    // terrain mask in `inputs->sky`: terrain and objects dim toward the
    // ambient floor in enclosures while the background takes a weaker dim
    // that eases in from open sky; in-world readable marks take the same
    // enclosure dim without lighting or particles; water, front layers and
    // the HUD keep the full ambient. If their resources cannot be prepared,
    // the full-colour path falls back to the ordinary lighting.
    bool global_illumination = false;
    renderer::gpu::Lighting global_lighting{};
};

class Presenter {
public:
    // The passes on `device`, which outlives it, for screens of `format` (the
    // swapchain's, SDL_GetGPUSwapchainTextureFormat): B8G8R8A8_UNORM or
    // R8G8B8A8_UNORM, those of SDL's SDR swapchains. Other formats are
    // refused. With a `clear` index, the pixels of that index show nothing:
    // the screen keeps what it holds under them, as under a sprite's index 0,
    // so a picture can be shown over another.
    [[nodiscard]] static std::expected<Presenter, std::string> create(const wh::sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format,
                                                                      std::optional<std::uint8_t> clear = std::nullopt);

    // The GPU renderer's target resolved into the full-colour game image with
    // `effects`' drop shadow, lighting, particles and bloom, and the image shown over
    // `place` of the screen, recorded into `commands`; the rest of the screen
    // keeps what it holds. With a `clear` index the target is shown directly
    // through the palette instead, as the HUD's own clear picture needs, which
    // keeps the drop shadow. A screen
    // without a texture (a minimised window's) or a place without pixels
    // draws nothing. A presenter with a clear index leaves the screen's alpha
    // as it is. The presenter commits its cached sky terrain once `commands`
    // is submitted successfully; a cancelled buffer leaves the upload to be
    // sent again.
    [[nodiscard]] std::expected<void, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette,
                                                        const FrameEffects& effects = {}) const;

    // The same for a picture the CPU drew, as uploaded last. The CPU marks no
    // layers, so the picture has no effects.
    [[nodiscard]] std::expected<void, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const CPUPicture& picture,
                                                        const renderer::Palette& palette) const;

    // A world picture uses the palette directly if its full-colour pass
    // cannot be prepared. The drop shadow still works on that path.
    [[nodiscard]] const std::optional<std::string>& fallback_reason() const { return resolve_error_; }

    // Global illumination falls back to the full-colour picture's lighting
    // when its radiance cascades cannot be prepared; this says why, once.
    [[nodiscard]] const std::optional<std::string>& global_illumination_fallback_reason() const { return rc_error_; }

private:
    friend struct testing::PresenterAccess;

    // What the palette shader reads, `width` by `height` pixels: the indices,
    // the layer of each and whether a caster drew it.
    struct Planes {
        std::array<SDL_GPUTexture*, 3> textures{};
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    [[nodiscard]] std::expected<void, std::string> draw_planes(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const Planes& planes, const renderer::Palette& palette,
        const std::optional<renderer::gpu::DropShadow>& shadow) const;

    [[nodiscard]] std::expected<void, std::string> draw_colour(
        SDL_GPUCommandBuffer* commands, const wh::sdl::CommandBuffer& submitted,
        const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place, const GPURenderer& renderer,
        const renderer::Palette& palette, const FrameEffects& effects) const;

    // Makes the full-colour path's pipelines the first time a GPU world
    // picture needs them, so a presenter for a CPU picture never asks the
    // GPU for the integer game image's format or pipelines.
    [[nodiscard]] std::expected<void, std::string> ensure_resolve() const;
    [[nodiscard]] std::expected<void, std::string> ensure_bloom() const;
    [[nodiscard]] std::expected<void, std::string> ensure_rc() const;

    // The game image is made again when it was another size.
    [[nodiscard]] std::expected<void, std::string> fit_image(std::int32_t width, std::int32_t height, bool bloom) const;
    // The radiance cascades' floating-point targets, their sky grid and
    // their lit image are made again when the game image was another size.
    [[nodiscard]] std::expected<void, std::string> fit_rc(std::int32_t width, std::int32_t height) const;

    // The bloom's `columns` by `rows` grid textures.
    [[nodiscard]] std::expected<void, std::string> fit_grid(std::int32_t columns, std::int32_t rows) const;

    // The sky's map terrain mask: R8_UINT, one byte a map pixel, nonzero
    // where terrain casts sky shadows. Shared with a submission callback, which
    // commits the uploaded descriptor only once its buffer is submitted.
    struct Terrain {
        explicit Terrain(SDL_GPUDevice* device)
            : texture(nullptr, {.device = device})
            , fine(nullptr, {.device = device})
            , coarse(nullptr, {.device = device})
            , transfer(nullptr, {.device = device}) {}

        wh::sdl::GPUTexture texture;
        wh::sdl::GPUTexture fine;
        wh::sdl::GPUTexture coarse;
        std::int32_t fine_width = 0;
        std::int32_t fine_height = 0;
        std::int32_t coarse_width = 0;
        std::int32_t coarse_height = 0;
        wh::sdl::GPUTransferBuffer transfer;
        std::uint32_t transfer_size = 0;
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::int32_t stride = 0;
        std::uint64_t revision = 0;
        const std::uint8_t* source = nullptr;
        bool uploaded = false;
        std::uint64_t generation = 0;
        // The committed map bytes, row by row without padding, for finding the
        // changed rectangle of the next revision. A zero width or height means
        // a texture recreation or full cycling upload is pending submission, so
        // a cancelled frame forces the next one to upload the whole map.
        std::vector<std::uint8_t> pixels;
        std::int32_t pixels_width = 0;
        std::int32_t pixels_height = 0;
        // Advances only when the map bytes actually change, so descriptor-only
        // revisions do not invalidate the sky cache.
        std::uint64_t content_revision = 0;
        // Test-visible accounting of the upload work actually sent.
        std::uint64_t uploads = 0;
        std::uint64_t uploaded_bytes = 0;
        std::uint64_t hierarchy_bytes = 0;
        std::uint64_t copy_passes = 0;
        std::uint64_t upload_regions = 0;
        std::uint32_t last_row_pitch = 0;
        std::uint64_t scan_bytes = 0;
    };

    // The radiance cascades' sky result: the map's cells' open-ray counts in
    // an R8_UINT texture, keyed by the terrain revision and the anchored grid.
    // Shared with a submission callback, which commits the key once the pass
    // that wrote it is submitted.
    struct SkyCache {
        explicit SkyCache(SDL_GPUDevice* device) : texture(nullptr, {.device = device}) {}

        wh::sdl::GPUTexture texture;
        std::int32_t columns = 0;
        std::int32_t rows = 0;
        bool valid = false;
        std::int32_t map_width = 0;
        std::int32_t map_height = 0;
        std::uint64_t content_revision = 0;
        std::int32_t anchor_column = 0;
        std::int32_t anchor_row = 0;
        std::int32_t grid_columns = 0;
        std::int32_t grid_rows = 0;
        std::int32_t cell = 0;
        std::uint64_t generation = 0;
        std::uint64_t builds = 0;
        std::uint64_t cells_updated = 0;
    };

    Presenter(SDL_GPUDevice* device, wh::sdl::GPUPipeline pipeline, wh::sdl::GPUPipeline cover,
              std::optional<std::uint8_t> clear)
        : device_(device)
        , pipeline_(std::move(pipeline))
        , cover_(std::move(cover))
        , terrain_(std::make_shared<Terrain>(device))
        , sky_cache_(std::make_shared<SkyCache>(device))
        , light_words_(nullptr, {.device = device})
        , light_transfer_(nullptr, {.device = device})
        , particle_words_(nullptr, {.device = device})
        , particle_transfer_(nullptr, {.device = device})
        , clear_(clear) {}

    SDL_GPUDevice* device_ = nullptr;
    // The screen format the full-colour path's present pipeline draws into.
    SDL_GPUTextureFormat format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    // Draws the palette's colours: over the screen's own, or added to them
    // when there is a clear index.
    wh::sdl::GPUPipeline pipeline_;
    // With a clear index, the pass before: the screen blacked out where the
    // picture is not clear.
    wh::sdl::GPUPipeline cover_;
    // The full-colour path: the index target resolved with the drop shadow,
    // lighting and particles, optionally bloomed, then placed on the screen.
    // The pipelines are made when needed; a preparation failure keeps this
    // presenter on the palette path.
    mutable wh::sdl::GPUPipeline resolve_;
    mutable wh::sdl::GPUPipeline present_image_;
    mutable wh::sdl::GPUPipeline bloom_source_;
    mutable wh::sdl::GPUPipeline blur_;
    mutable wh::sdl::GPUPipeline bloom_;
    mutable wh::sdl::GPUPipeline rc_emission_;
    mutable wh::sdl::GPUPipeline rc_sky_;
    mutable wh::sdl::GPUPipeline rc_flood_;
    mutable wh::sdl::GPUPipeline rc_occupancy_;
    mutable wh::sdl::GPUPipeline rc_rays_;
    mutable wh::sdl::GPUPipeline rc_merge_;
    mutable wh::sdl::GPUPipeline rc_gather_;
    mutable wh::sdl::GPUPipeline rc_resolve_;
    mutable std::optional<std::string> resolve_error_;
    mutable std::optional<std::string> rc_error_;
    // The integer game images: R16G16B16A16_UINT, drawn and read as storage
    // textures. `image_` holds the resolved picture, `lit_image_` the
    // radiance cascades' lit one and `bloomed_` its bloomed copy.
    mutable wh::sdl::GPUTexture image_;
    mutable wh::sdl::GPUTexture lit_image_;
    mutable wh::sdl::GPUTexture bloomed_;
    mutable std::int32_t image_width_ = 0;
    mutable std::int32_t image_height_ = 0;
    // The bloom's grid: R32G32B32A32_UINT, its bright source and blurred
    // result in `grid_`, the blur's first pass in `grid_other_`.
    mutable wh::sdl::GPUTexture grid_;
    mutable wh::sdl::GPUTexture grid_other_;
    mutable std::int32_t grid_width_ = 0;
    mutable std::int32_t grid_height_ = 0;
    // The radiance cascades' floating-point targets: R16G16B16A16_FLOAT,
    // except the distance-field pair's R16G16_FLOAT (or R16G16B16A16_FLOAT
    // when the GPU does not support it). `rc_emission_texture_` holds the
    // frame's light field, `rc_sdf_a_` and `rc_sdf_b_` the occluders' distance
    // field (ping-ponged), `rc_probe_` the gathered nearest cascade's probes,
    // `rc_raw_scratch_` the current cascade's raw ray entries, and `rc_ping_a_`
    // and `rc_ping_b_` the row-major atlases, run top down with separate ray
    // and merge passes writing the next lower cascade. `rc_mask_` holds the
    // occupancy pyramid's masks in the chosen unsigned format. The map-anchored
    // R8_UINT sky visibility grid at 4-pixel cells lives in
    // `sky_cache_->texture`; the R8_UINT terrain mask is cached in `terrain_`
    // and uploaded only when its bytes change, committing the upload or
    // descriptor once the command buffer is submitted.
    mutable wh::sdl::GPUTexture rc_emission_texture_;
    mutable wh::sdl::GPUTexture rc_sdf_a_;
    mutable wh::sdl::GPUTexture rc_sdf_b_;
    mutable wh::sdl::GPUTexture rc_probe_;
    mutable wh::sdl::GPUTexture rc_ping_a_;
    mutable wh::sdl::GPUTexture rc_ping_b_;
    mutable wh::sdl::GPUTexture rc_raw_scratch_;
    mutable std::array<wh::sdl::GPUTexture, 3> rc_mask_;
    mutable SDL_GPUTextureFormat mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::optional<SDL_GPUTextureFormat> mask_format_override_;
    mutable SDL_GPUTextureFormat sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::optional<SDL_GPUTextureFormat> sdf_format_override_;
    mutable std::int32_t rc_width_ = 0;
    mutable std::int32_t rc_height_ = 0;

    mutable std::shared_ptr<Terrain> terrain_;
    mutable std::shared_ptr<SkyCache> sky_cache_;
    // The resolve pass's light and particle storage buffers, and an empty
    // buffer bound when one has no records.
    mutable wh::sdl::GPUBuffer empty_;
    decltype(&SDL_CreateGPUTexture) create_texture_ = SDL_CreateGPUTexture;
    decltype(&SDL_CreateGPUBuffer) create_effect_buffer_ = SDL_CreateGPUBuffer;
    mutable wh::sdl::GPUBuffer light_words_;
    mutable std::uint32_t light_words_size_ = 0;
    mutable wh::sdl::GPUTransferBuffer light_transfer_;
    mutable std::uint32_t light_transfer_size_ = 0;
    mutable std::vector<std::uint32_t> light_upload_;
    mutable wh::sdl::GPUBuffer particle_words_;
    mutable std::uint32_t particle_words_size_ = 0;
    mutable wh::sdl::GPUTransferBuffer particle_transfer_;
    mutable std::uint32_t particle_transfer_size_ = 0;
    mutable std::vector<std::uint32_t> particle_upload_;
    std::optional<std::uint8_t> clear_;
};

}  // namespace wh::gpu
