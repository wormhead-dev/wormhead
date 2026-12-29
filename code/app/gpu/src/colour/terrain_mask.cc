// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/terrain_mask.hh>

#include <wh/sdl/messages.hh>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::SkyTerrain;
using wh::sdl::GPUTexture;
using wh::sdl::GPUTransferBuffer;
using wh::sdl::last_error;

// Rows uploaded to a texture are padded to a 256-byte pitch so D3D12's fast
// direct upload path is used instead of allocating a temporary committed
// resource; regions in one packed transfer buffer start on 512-byte
// boundaries.
constexpr std::size_t UPLOAD_ROW_ALIGN = 256;
constexpr std::size_t UPLOAD_REGION_ALIGN = 512;

struct PackedUploadRegion {
    SDL_GPUTexture* texture = nullptr;
    std::uint32_t offset = 0;
    std::uint32_t row_pitch = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool cycle = false;
};

struct PackedUpload {
    std::vector<std::uint8_t> bytes;
    std::vector<PackedUploadRegion> regions;
};

// Makes `texture` an R8_UINT grid of `want_width` by `want_height` when it is
// missing or has another shape.
std::expected<void, std::string> ensure_r8_texture(SDL_GPUDevice* device, TextureMaker make, GPUTexture& texture,
                                                   std::int32_t& width, std::int32_t& height, std::int32_t want_width,
                                                   std::int32_t want_height) {
    if (texture != nullptr && width == want_width && height == want_height) {
        return {};
    }

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8_UINT;
    info.usage = SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
    info.width = static_cast<std::uint32_t>(want_width);
    info.height = static_cast<std::uint32_t>(want_height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    texture.reset(make(device, &info));
    width = texture ? want_width : 0;
    height = texture ? want_height : 0;
    if (!texture) {
        return std::unexpected(last_error());
    }

    return {};
}

// Appends one upload rectangle to the packed transfer buffer, copying each
// row through `copy_row(row, destination, row_width)`.
template <typename CopyRow>
void pack_upload_region(PackedUpload& pack, SDL_GPUTexture* texture, std::int32_t x, std::int32_t y, std::int32_t width,
                        std::int32_t height, bool full, const CopyRow& copy_row) {
    const auto row_pitch = static_cast<std::uint32_t>((static_cast<std::size_t>(width) + UPLOAD_ROW_ALIGN - 1) /
                                                      UPLOAD_ROW_ALIGN * UPLOAD_ROW_ALIGN);
    const std::size_t offset =
        (pack.bytes.size() + UPLOAD_REGION_ALIGN - 1) / UPLOAD_REGION_ALIGN * UPLOAD_REGION_ALIGN;
    pack.bytes.resize(offset + static_cast<std::size_t>(row_pitch) * static_cast<std::size_t>(height));
    for (std::int32_t row = 0; row < height; ++row) {
        copy_row(row, pack.bytes.data() + offset + static_cast<std::size_t>(row) * static_cast<std::size_t>(row_pitch),
                 static_cast<std::size_t>(width));
    }

    pack.regions.push_back({.texture = texture,
                            .offset = static_cast<std::uint32_t>(offset),
                            .row_pitch = row_pitch,
                            .x = x,
                            .y = y,
                            .width = width,
                            .height = height,
                            .cycle = full});
}

// Uploads every region in `pack` through one mapped transfer buffer and one
// copy pass.
std::expected<void, std::string> commit_packed_upload(SDL_GPUDevice* device, SDL_GPUCommandBuffer* commands,
                                                      const PackedUpload& pack, GPUTransferBuffer& transfer,
                                                      std::uint32_t& transfer_size) {
    if (pack.regions.empty()) {
        return {};
    }

    const auto bytes_size = static_cast<std::uint32_t>(pack.bytes.size());
    if (bytes_size > transfer_size) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = bytes_size;
        transfer.reset(SDL_CreateGPUTransferBuffer(device, &info));
        transfer_size = transfer ? bytes_size : 0;
        if (!transfer) {
            return std::unexpected(last_error());
        }
    }

    void* mapped = SDL_MapGPUTransferBuffer(device, transfer.get(), true);
    if (mapped == nullptr) {
        return std::unexpected(last_error());
    }

    std::memcpy(mapped, pack.bytes.data(), bytes_size);
    SDL_UnmapGPUTransferBuffer(device, transfer.get());
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    for (const PackedUploadRegion& region : pack.regions) {
        const SDL_GPUTextureTransferInfo from{.transfer_buffer = transfer.get(),
                                              .offset = region.offset,
                                              .pixels_per_row = region.row_pitch,
                                              .rows_per_layer = static_cast<std::uint32_t>(region.height)};
        SDL_GPUTextureRegion to{};
        to.texture = region.texture;
        to.x = static_cast<std::uint32_t>(region.x);
        to.y = static_cast<std::uint32_t>(region.y);
        to.z = 0;
        to.w = static_cast<std::uint32_t>(region.width);
        to.h = static_cast<std::uint32_t>(region.height);
        to.d = 1;
        SDL_UploadToGPUTexture(copy, &from, &to, region.cycle);
    }

    SDL_EndGPUCopyPass(copy);
    return {};
}

// One full `side` by `side` tile's 3-state terrain occupancy: 0 empty, 1 mixed
// (including partial edge tiles), 2 solid.
std::uint8_t tile_state_at(const SkyTerrain& sky, std::int32_t side, std::int32_t tile_x, std::int32_t tile_y) {
    const std::int32_t left = tile_x * side;
    const std::int32_t top = tile_y * side;
    if (left + side > sky.width || top + side > sky.height) {
        return 1;
    }

    bool any = false;
    bool all = true;
    for (std::int32_t y = top; y < top + side; ++y) {
        for (std::int32_t x = left; x < left + side; ++x) {
            const bool cast = sky.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(sky.stride)) +
                                         static_cast<std::size_t>(x)] != 0;
            any = any || cast;
            all = all && cast;
        }
    }

    return static_cast<std::uint8_t>(!any ? 0 : (all ? 2 : 1));
}

// The 3-state occupancy of the full `side` by `side` tiles in the rung
// `[left, right)` by `[top, bottom)`, row by row.
std::vector<std::uint8_t> tile_states_rect(const SkyTerrain& sky, std::int32_t side, std::int32_t left_tile,
                                           std::int32_t top_tile, std::int32_t right_tile, std::int32_t bottom_tile) {
    const auto across = static_cast<std::size_t>(right_tile - left_tile);
    const auto down = static_cast<std::size_t>(bottom_tile - top_tile);
    std::vector<std::uint8_t> states(across * down, 1);
    for (std::int32_t tile_y = top_tile; tile_y < bottom_tile; ++tile_y) {
        for (std::int32_t tile_x = left_tile; tile_x < right_tile; ++tile_x) {
            states.at((static_cast<std::size_t>(tile_y - top_tile) * across) +
                      static_cast<std::size_t>(tile_x - left_tile)) = tile_state_at(sky, side, tile_x, tile_y);
        }
    }

    return states;
}

// The map's hint of what changed, held to the map; none when it names no
// pixel of it.
std::optional<TerrainMask::Rect> hinted_rect(const SkyTerrain& sky) {
    if (!sky.dirty) {
        return std::nullopt;
    }

    const TerrainMask::Rect hint{.left = std::clamp(sky.dirty->left, 0, sky.width),
                                 .top = std::clamp(sky.dirty->top, 0, sky.height),
                                 .right = std::clamp(sky.dirty->right, 0, sky.width),
                                 .bottom = std::clamp(sky.dirty->bottom, 0, sky.height)};
    if (hint.right > hint.left && hint.bottom > hint.top) {
        return hint;
    }

    return std::nullopt;
}

// The smallest rectangle that holds every byte of `sky` that differs from
// `committed`, the map's bytes row by row without padding; without pixels
// when none differs. `scanned` counts the bytes compared.
TerrainMask::Rect changed_rect(const SkyTerrain& sky, std::span<const std::uint8_t> committed, std::uint64_t& scanned) {
    const auto width_size = static_cast<std::size_t>(sky.width);
    TerrainMask::Rect rect{.left = sky.width, .top = sky.height, .right = 0, .bottom = 0};
    for (std::int32_t y = 0; y < sky.height; ++y) {
        const std::uint8_t* source_row =
            sky.pixels.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(sky.stride));
        const std::uint8_t* old_row = committed.data() + (static_cast<std::size_t>(y) * width_size);
        scanned += width_size;
        if (std::memcmp(source_row, old_row, width_size) == 0) {
            continue;
        }

        std::int32_t first = 0;
        while (first < sky.width && source_row[first] == old_row[first]) {
            ++first;
        }

        std::int32_t last = sky.width - 1;
        while (last > first && source_row[last] == old_row[last]) {
            --last;
        }

        rect.left = std::min(rect.left, first);
        rect.right = std::max(rect.right, last + 1);
        rect.top = std::min(rect.top, y);
        rect.bottom = std::max(rect.bottom, y + 1);
    }

    return rect;
}

// `rect` of `sky`'s bytes, row by row without padding.
std::vector<std::uint8_t> unpadded(const SkyTerrain& sky, const TerrainMask::Rect& rect) {
    const auto rect_width = static_cast<std::size_t>(rect.right - rect.left);
    std::vector<std::uint8_t> bytes(rect_width * static_cast<std::size_t>(rect.bottom - rect.top));
    for (std::int32_t row = rect.top; row < rect.bottom; ++row) {
        std::memcpy(bytes.data() + (static_cast<std::size_t>(row - rect.top) * rect_width),
                    sky.pixels.data() + (static_cast<std::size_t>(row) * static_cast<std::size_t>(sky.stride)) +
                        static_cast<std::size_t>(rect.left),
                    rect_width);
    }

    return bytes;
}

}  // namespace

bool has_sky_terrain(const SkyTerrain& sky) {
    if (sky.width <= 0 || sky.height <= 0 || sky.stride < sky.width) {
        return false;
    }

    const auto width = static_cast<std::size_t>(sky.width);
    const auto height = static_cast<std::size_t>(sky.height);
    const auto stride = static_cast<std::size_t>(sky.stride);
    if (height - 1 > std::numeric_limits<std::size_t>::max() / stride) {
        return false;
    }

    const std::size_t last_row = (height - 1) * stride;
    if (width > std::numeric_limits<std::size_t>::max() - last_row) {
        return false;
    }

    return sky.pixels.size() >= last_row + width;
}

TerrainMask::TerrainMask(SDL_GPUDevice* device) : device_(device), state_(std::make_shared<State>(device)) {}

std::expected<TerrainMask::Change, std::string> TerrainMask::update(const wh::sdl::CommandBuffer& commands,
                                                                    const SkyTerrain& sky, TextureMaker make) {
    State& state = *state_;
    Change change{.content_revision = state.content_revision};
    const bool changed = !state.uploaded || state.texture == nullptr || state.width != sky.width ||
                         state.height != sky.height || state.stride != sky.stride || state.revision != sky.revision ||
                         state.source != sky.pixels.data();
    if (!changed) {
        return change;
    }

    const auto width_size = static_cast<std::size_t>(sky.width);
    const auto height_size = static_cast<std::size_t>(sky.height);
    const bool shape_same = state.texture != nullptr && state.width == sky.width && state.height == sky.height &&
                            state.fine != nullptr && state.coarse != nullptr && state.pixels_width == sky.width &&
                            state.pixels_height == sky.height && state.pixels.size() == width_size * height_size;
    std::uint64_t scanned_bytes = 0;
    Rect dirty{.left = 0, .top = 0, .right = sky.width, .bottom = sky.height};
    if (shape_same) {
        // A hint is only valid for the same pixel buffer: a new map reusing
        // this mask must scan even when its revision follows the old one by
        // one.
        std::optional<Rect> hinted;
        if (state.source == sky.pixels.data() && sky.revision == state.revision + 1) {
            hinted = hinted_rect(sky);
        }

        dirty = hinted ? *hinted : changed_rect(sky, state.pixels, scanned_bytes);
    }

    auto shared = state_;
    const std::int32_t stride = sky.stride;
    const std::uint64_t revision = sky.revision;
    const std::uint8_t* source = sky.pixels.data();
    if (dirty.right <= dirty.left || dirty.bottom <= dirty.top) {
        // A descriptor-only revision: no terrain, hierarchy or sky work is
        // needed, just commit the new metadata.
        state.uploaded = false;
        const std::uint64_t generation = ++shared->generation;
        commands.after_submit([shared, generation, stride, revision, source] {
            if (shared->generation != generation) {
                return;
            }

            shared->stride = stride;
            shared->revision = revision;
            shared->source = source;
            shared->uploaded = true;
        });
        return change;
    }

    change.content = true;
    change.dirty = dirty;
    change.content_revision = state.content_revision + 1;
    // The changed bytes, which the next frame's are compared with once this
    // one is submitted.
    auto kept = std::make_shared<std::vector<std::uint8_t>>(unpadded(sky, dirty));
    const auto sent = upload(commands.get(), sky, dirty, !shape_same, make);
    if (!sent) {
        return std::unexpected(sent.error());
    }

    state.uploaded = false;
    if (sent->lost_pixels) {
        state.pixels_width = 0;
        state.pixels_height = 0;
    }

    const std::uint64_t generation = ++shared->generation;
    commands.after_submit([shared, generation, stride, revision, source, content_revision = change.content_revision,
                           width = sky.width, height = sky.height, counts = *sent, scanned_bytes,
                           replace_pixels = !shape_same, dirty, kept] {
        if (shared->generation != generation) {
            return;
        }

        shared->stride = stride;
        shared->revision = revision;
        shared->source = source;
        shared->uploaded = true;
        shared->content_revision = content_revision;
        shared->uploads += 1;
        shared->uploaded_bytes += counts.terrain_bytes;
        shared->hierarchy_bytes += counts.hierarchy_bytes;
        shared->copy_passes += counts.copy_passes;
        shared->upload_regions += counts.regions;
        shared->last_row_pitch = counts.last_row_pitch;
        shared->scan_bytes += scanned_bytes;
        shared->pixels_width = width;
        shared->pixels_height = height;
        if (replace_pixels) {
            shared->pixels = std::move(*kept);
            return;
        }

        const auto rect_width = static_cast<std::size_t>(dirty.right - dirty.left);
        for (std::int32_t row = dirty.top; row < dirty.bottom; ++row) {
            std::memcpy(shared->pixels.data() +
                            (static_cast<std::size_t>(row) * static_cast<std::size_t>(shared->pixels_width)) +
                            static_cast<std::size_t>(dirty.left),
                        kept->data() + (static_cast<std::size_t>(row - dirty.top) * rect_width), rect_width);
        }
    });
    return change;
}

std::expected<TerrainMask::Sent, std::string> TerrainMask::upload(SDL_GPUCommandBuffer* commands, const SkyTerrain& sky,
                                                                  const Rect& dirty, bool shape_changed,
                                                                  TextureMaker make) {
    State& state = *state_;
    Sent sent;
    const bool terrain_recreated = state.texture == nullptr || state.width != sky.width || state.height != sky.height;
    if (auto ensured =
            ensure_r8_texture(device_, make, state.texture, state.width, state.height, sky.width, sky.height);
        !ensured) {
        return std::unexpected(std::move(ensured.error()));
    }

    // A texture made again has lost the old contents, and a cycling upload
    // leaves the texture undefined, until this frame is submitted.
    const bool full = dirty.left == 0 && dirty.top == 0 && dirty.right == sky.width && dirty.bottom == sky.height;
    sent.lost_pixels = terrain_recreated || full;

    PackedUpload pack;
    const std::int32_t rect_width = dirty.right - dirty.left;
    const std::int32_t rect_height = dirty.bottom - dirty.top;
    pack_upload_region(pack, state.texture.get(), dirty.left, dirty.top, rect_width, rect_height, full,
                       [&](std::int32_t row, std::uint8_t* destination, std::size_t row_width) {
                           std::memcpy(
                               destination,
                               sky.pixels.data() +
                                   (static_cast<std::size_t>(dirty.top + row) * static_cast<std::size_t>(sky.stride)) +
                                   static_cast<std::size_t>(dirty.left),
                               row_width);
                       });
    sent.last_row_pitch = pack.regions.back().row_pitch;
    sent.terrain_bytes = static_cast<std::uint64_t>(rect_width) * static_cast<std::uint64_t>(rect_height);

    // One grid of `side` by `side` pixel tiles: the tiles `dirty` touches,
    // or all of them when the grid is made again.
    const auto pack_tiles = [&](std::int32_t side, GPUTexture& texture, std::int32_t& stored_across,
                                std::int32_t& stored_down) -> std::expected<void, std::string> {
        const std::int32_t texture_across = (sky.width + side - 1) / side;
        const std::int32_t texture_down = (sky.height + side - 1) / side;
        const bool recreated = texture == nullptr || stored_across != texture_across || stored_down != texture_down;
        const bool rebuild = shape_changed || recreated;
        if (auto ensured =
                ensure_r8_texture(device_, make, texture, stored_across, stored_down, texture_across, texture_down);
            !ensured) {
            return ensured;
        }

        if (recreated) {
            sent.lost_pixels = true;
        }

        std::int32_t left_tile = 0;
        std::int32_t top_tile = 0;
        std::int32_t right_tile = texture_across;
        std::int32_t bottom_tile = texture_down;
        if (!rebuild) {
            left_tile = std::clamp(dirty.left / side, 0, texture_across);
            top_tile = std::clamp(dirty.top / side, 0, texture_down);
            right_tile = std::clamp((dirty.right + side - 1) / side, 0, texture_across);
            bottom_tile = std::clamp((dirty.bottom + side - 1) / side, 0, texture_down);
            if (right_tile <= left_tile || bottom_tile <= top_tile) {
                return {};
            }
        }

        const std::vector<std::uint8_t> states =
            tile_states_rect(sky, side, left_tile, top_tile, right_tile, bottom_tile);
        sent.hierarchy_bytes += states.size();
        const std::int32_t rect_across = right_tile - left_tile;
        const std::int32_t rect_down = bottom_tile - top_tile;
        const bool whole =
            left_tile == 0 && top_tile == 0 && rect_across == texture_across && rect_down == texture_down;
        if (whole) {
            sent.lost_pixels = true;
        }

        pack_upload_region(
            pack, texture.get(), left_tile, top_tile, rect_across, rect_down, whole,
            [&](std::int32_t row, std::uint8_t* destination, std::size_t row_width) {
                std::memcpy(destination,
                            states.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(rect_across),
                            row_width);
            });
        return {};
    };

    constexpr std::int32_t FINE_TILE = 4;
    constexpr std::int32_t COARSE_TILE = 16;
    if (auto packed = pack_tiles(FINE_TILE, state.fine, state.fine_width, state.fine_height); !packed) {
        return std::unexpected(std::move(packed.error()));
    }

    if (auto packed = pack_tiles(COARSE_TILE, state.coarse, state.coarse_width, state.coarse_height); !packed) {
        return std::unexpected(std::move(packed.error()));
    }

    if (auto uploaded = commit_packed_upload(device_, commands, pack, state.transfer, state.transfer_size); !uploaded) {
        return std::unexpected(std::move(uploaded.error()));
    }

    sent.copy_passes = 1;
    sent.regions = pack.regions.size();
    return sent;
}

}  // namespace wh::gpu
