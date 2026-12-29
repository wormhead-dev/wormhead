// SPDX-License-Identifier: GPL-3.0-or-later
// The map's terrain on the GPU, as the sky's light reads it.
#pragma once

#include <colour/colour_pass.hh>

#include <wh/renderer/gpu/effects.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// Whether `sky` holds a usable map terrain mask.
[[nodiscard]] bool has_sky_terrain(const renderer::gpu::SkyTerrain& sky);

// The sky's map terrain mask on the GPU: R8_UINT, one byte a map pixel,
// nonzero where terrain casts sky shadows, and beside it the occupancy of the
// map's 4-by-4 and 16-by-16 pixel tiles, which the sky's rays step over. A
// frame uploads only the rectangle of bytes that changed. What it uploads
// counts once its command buffer is submitted: a cancelled buffer leaves the
// upload to be sent again.
class TerrainMask {
public:
    explicit TerrainMask(SDL_GPUDevice* device);

    // A rectangle of the map's pixels: `right` and `bottom` are one past its
    // last column and row.
    struct Rect {
        std::int32_t left = 0;
        std::int32_t top = 0;
        std::int32_t right = 0;
        std::int32_t bottom = 0;
    };

    // What a frame changes of the mask.
    struct Change {
        // Whether the map's bytes changed, and the pixels that did.
        bool content = false;
        Rect dirty{};
        // The count of such changes with this frame's: one more than the
        // submitted frames' when the bytes changed.
        std::uint64_t content_revision = 0;
    };

    // Brings the mask up to `sky`, a usable map (has_sky_terrain()): the
    // bytes that changed are found, by the map's own hint or by comparing
    // with the bytes last submitted, and uploaded in one copy pass of
    // `commands`; they are the mask's once `commands` is submitted.
    [[nodiscard]] std::expected<Change, std::string> update(const wh::sdl::CommandBuffer& commands,
                                                            const renderer::gpu::SkyTerrain& sky, TextureMaker make);

    // The mask and its two tile grids, null until a map was uploaded, and
    // their sizes.
    [[nodiscard]] SDL_GPUTexture* texture() const { return state_->texture.get(); }

    [[nodiscard]] SDL_GPUTexture* fine() const { return state_->fine.get(); }

    [[nodiscard]] SDL_GPUTexture* coarse() const { return state_->coarse.get(); }

    [[nodiscard]] std::int32_t width() const { return state_->width; }

    [[nodiscard]] std::int32_t height() const { return state_->height; }

    [[nodiscard]] std::int32_t fine_width() const { return state_->fine_width; }

    [[nodiscard]] std::int32_t fine_height() const { return state_->fine_height; }

    [[nodiscard]] std::int32_t coarse_width() const { return state_->coarse_width; }

    [[nodiscard]] std::int32_t coarse_height() const { return state_->coarse_height; }

private:
    friend struct testing::PresenterAccess;

    // Shared with a submission callback, which commits the uploaded
    // descriptor only once its buffer is submitted.
    struct State {
        explicit State(SDL_GPUDevice* device)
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

    // What one frame's upload sent.
    struct Sent {
        std::uint64_t terrain_bytes = 0;
        std::uint64_t hierarchy_bytes = 0;
        std::uint64_t copy_passes = 0;
        std::uint64_t regions = 0;
        std::uint32_t last_row_pitch = 0;
        // Whether a texture was made again or replaced whole: its old pixels
        // are gone until the frame is submitted.
        bool lost_pixels = false;
    };

    // Packs `dirty` of the mask, and the tiles of both grids it touches, into
    // one aligned transfer buffer and one copy pass. With `shape_changed` the
    // grids are built whole.
    [[nodiscard]] std::expected<Sent, std::string> upload(SDL_GPUCommandBuffer* commands,
                                                          const renderer::gpu::SkyTerrain& sky, const Rect& dirty,
                                                          bool shape_changed, TextureMaker make);

    SDL_GPUDevice* device_ = nullptr;
    std::shared_ptr<State> state_;
};

}  // namespace wh::gpu
