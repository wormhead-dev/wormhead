// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/gpu_renderer.hh>

#include <index_texture.hh>
#include <pipelines.hh>
#include <shader_code.hh>
#include <under_copies.hh>

#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/messages.hh>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::gpu {

namespace {

using renderer::gpu::Blit;
using renderer::gpu::Dither;
using renderer::gpu::Fill;
using renderer::gpu::FrameOps;
using renderer::gpu::Layer;
using renderer::gpu::LayerMark;
using renderer::gpu::Op;
using renderer::gpu::Pixel;
using renderer::gpu::Pixels;
using renderer::gpu::Texture;
using renderer::gpu::TextureId;
using wh::sdl::GPUBuffer;
using wh::sdl::GPUPipeline;
using wh::sdl::GPUTexture;
using wh::sdl::last_error;

// Drawn into, and read by the pass that turns indices into colours.
constexpr SDL_GPUTextureUsageFlags INDEX_USAGE = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | INDEX_READ;
// The blit shader reads its buffers a word at a time.
constexpr std::size_t WORD = 4;
// A grouped blit blends whole groups of four columns.
constexpr std::int32_t GROUP = 4;
// ops.hlsl's numbers for the rules: BlitRule's, then the dither's.
constexpr std::int32_t RULE_COPY = 0;
constexpr std::int32_t RULE_KEYED = 1;
constexpr std::int32_t RULE_GROUPED = 2;
constexpr std::int32_t RULE_OVER_OPAQUE = 3;
constexpr std::int32_t RULE_OVER_BACKGROUND = 4;
constexpr std::int32_t RULE_CLEAR = 5;
constexpr std::int32_t RULE_DITHER = 6;
static_assert(std::to_underlying(renderer::BlitRule::COPY) == RULE_COPY);
static_assert(std::to_underlying(renderer::BlitRule::KEYED) == RULE_KEYED);
static_assert(std::to_underlying(renderer::BlitRule::GROUPED) == RULE_GROUPED);
static_assert(std::to_underlying(renderer::BlitRule::OVER_OPAQUE) == RULE_OVER_OPAQUE);
static_assert(std::to_underlying(renderer::BlitRule::OVER_BACKGROUND) == RULE_OVER_BACKGROUND);
static_assert(std::to_underlying(renderer::BlitRule::CLEAR) == RULE_CLEAR);
// The blit shader's axes: bits 0 and 1 for x's from_rows and backward, 2
// and 3 for y's.
constexpr std::int32_t X_FROM_ROWS = 1;
constexpr std::int32_t X_BACKWARD = 2;
constexpr std::int32_t Y_FROM_ROWS = 4;
constexpr std::int32_t Y_BACKWARD = 8;

// ops.hlsl's uniform blocks, as std140 and HLSL both lay them out: rows of
// four words.
struct FillUniforms {
    std::array<std::uint32_t, 4> fill{};
};

struct BlitUniforms {
    std::array<std::int32_t, 4> place{};
    std::array<std::int32_t, 4> reading{};
    std::array<std::int32_t, 4> picture{};
    std::array<std::int32_t, 4> limits{};
};

// A pixel as pixel_vs reads it: x, y, index, 0.
using PixelRecord = std::array<std::int32_t, 4>;

// The ops' targets, as ops.hlsl writes them: the indices, the layers, the
// casts.
constexpr std::size_t CASTS_TARGET = 2;
constexpr std::uint32_t OP_TARGETS = 3;

// An op's pipeline: a casting one writes all three targets, a plain one
// leaves the casts as they are.
GPUPipeline make_op_pipeline(SDL_GPUDevice* device, const shaders::ShaderCode& vertex,
                             const shaders::ShaderCode& fragment, bool casting) {
    std::array<SDL_GPUColorTargetDescription, OP_TARGETS> targets{};
    for (SDL_GPUColorTargetDescription& target : targets) {
        target.format = INDEX_FORMAT;
    }

    if (!casting) {
        targets.at(CASTS_TARGET).blend_state.enable_color_write_mask = true;
        targets.at(CASTS_TARGET).blend_state.color_write_mask = 0;
    }

    return make_pipeline(device, vertex, fragment, targets);
}

// A picture's bytes padded to whole words, at least one: a buffer cannot
// be empty.
std::size_t padded(std::size_t size) { return std::max(WORD, ((size + WORD - 1) / WORD) * WORD); }

std::int32_t columns(const renderer::ClipRect& area) { return area.right - area.left; }

std::int32_t rows(const renderer::ClipRect& area) { return area.bottom - area.top; }

std::int32_t axes(const Blit& blit) {
    return (blit.read_x.from_rows ? X_FROM_ROWS : 0) | (blit.read_x.backward ? X_BACKWARD : 0) |
           (blit.read_y.from_rows ? Y_FROM_ROWS : 0) | (blit.read_y.backward ? Y_BACKWARD : 0);
}

BlitUniforms blit_uniforms(const Blit& blit, const std::array<std::int32_t, 4>& shape) {
    const renderer::ClipRect& area = blit.area;
    const std::int64_t pixels = static_cast<std::int64_t>(columns(area)) * rows(area);
    const std::int32_t grouped = blit.rule == renderer::BlitRule::GROUPED ? columns(area) - (columns(area) % GROUP) : 0;
    return {.place = {area.left, area.top, columns(area), rows(area)},
            .reading = {blit.origin_x, blit.origin_y, axes(blit), std::to_underlying(blit.rule)},
            .picture = shape,
            .limits = {static_cast<std::int32_t>(std::clamp<std::int64_t>(blit.written, 0, pixels)), grouped,
                       blit.table.has_value() ? 1 : 0, 0}};
}

BlitUniforms dither_uniforms(const Dither& dither, const std::array<std::int32_t, 4>& shape) {
    const renderer::ClipRect& area = dither.area;
    return {.place = {area.left, area.top, columns(area), rows(area)},
            .reading = {dither.origin_x, dither.origin_y, 0, RULE_DITHER},
            .picture = shape,
            .limits = {0, 0, 0, static_cast<std::int32_t>(dither.parity & 1U)}};
}

}  // namespace

GPURenderer::GPURenderer(SDL_GPUDevice* device, std::int32_t width, std::int32_t height)
    : device_(device)
    , width_(width)
    , height_(height)
    , target_(nullptr, {.device = device})
    , layers_(nullptr, {.device = device})
    , casts_(nullptr, {.device = device})
    , under_(nullptr, {.device = device})
    , fill_pipelines_{.plain = {nullptr, {.device = device}}, .casting = {nullptr, {.device = device}}}
    , pixel_pipelines_{.plain = {nullptr, {.device = device}}, .casting = {nullptr, {.device = device}}}
    , blit_pipelines_{.plain = {nullptr, {.device = device}}, .casting = {nullptr, {.device = device}}}
    , pixel_records_(nullptr, {.device = device})
    , transfer_(nullptr, {.device = device}) {}

std::expected<GPURenderer, std::string> GPURenderer::create(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                            std::int32_t height) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("an index target needs a width and a height");
    }

    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, INDEX_FORMAT, SDL_GPU_TEXTURETYPE_2D, INDEX_USAGE)) {
        return std::unexpected("the GPU cannot draw into an R8_UINT texture");
    }

    GPURenderer made(gpu, width, height);
    for (const bool casting : {false, true}) {
        GPUPipeline& fill = casting ? made.fill_pipelines_.casting : made.fill_pipelines_.plain;
        GPUPipeline& pixel = casting ? made.pixel_pipelines_.casting : made.pixel_pipelines_.plain;
        GPUPipeline& blit = casting ? made.blit_pipelines_.casting : made.blit_pipelines_.plain;
        fill = make_op_pipeline(gpu, shaders::OP_QUAD_VS, shaders::FILL_PS, casting);
        pixel = make_op_pipeline(gpu, shaders::PIXEL_VS, shaders::PIXEL_PS, casting);
        blit = make_op_pipeline(gpu, shaders::OP_QUAD_VS, shaders::BLIT_PS, casting);
        if (!fill || !pixel || !blit) {
            return std::unexpected(last_error());
        }
    }

    if (auto targets = made.make_targets(device, width, height); !targets) {
        return std::unexpected(std::move(targets.error()));
    }

    return made;
}

std::expected<void, std::string> GPURenderer::resize(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                     std::int32_t height) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("an index target needs a width and a height");
    }

    if (width == width_ && height == height_) {
        return {};
    }

    return make_targets(device, width, height);
}

std::expected<void, std::string> GPURenderer::make_targets(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                           std::int32_t height) {
    SDL_GPUDevice* gpu = device.get();
    GPUTexture target = make_index_texture(gpu, INDEX_USAGE, width, height);
    GPUTexture layers = make_index_texture(gpu, INDEX_USAGE, width, height);
    GPUTexture casts = make_index_texture(gpu, INDEX_USAGE, width, height);
    GPUTexture under = make_index_texture(gpu, INDEX_READ, width, height);
    if (!target || !layers || !casts || !under) {
        return std::unexpected(last_error());
    }

    // A new texture holds whatever its memory held, and a new back buffer
    // is all 0.
    auto commands = wh::sdl::CommandBuffer::acquire(device);
    if (!commands) {
        return std::unexpected(commands.error());
    }

    // A pass that only clears: it ends where it begins. BACK is 0.
    static_assert(std::to_underlying(Layer::BACK) == 0);
    std::array<SDL_GPUColorTargetInfo, OP_TARGETS> cleared{};
    const std::array<SDL_GPUTexture*, OP_TARGETS> textures{target.get(), layers.get(), casts.get()};
    for (std::size_t index = 0; index < OP_TARGETS; ++index) {
        cleared.at(index).texture = textures.at(index);
        cleared.at(index).load_op = SDL_GPU_LOADOP_CLEAR;
        cleared.at(index).store_op = SDL_GPU_STOREOP_STORE;
    }

    if (!wh::sdl::RenderPass(SDL_BeginGPURenderPass(commands->get(), cleared.data(), OP_TARGETS, nullptr))) {
        return std::unexpected(last_error());
    }

    if (auto submitted = commands->submit(); !submitted) {
        return std::unexpected(submitted.error());
    }

    target_ = std::move(target);
    layers_ = std::move(layers);
    casts_ = std::move(casts);
    under_ = std::move(under);
    width_ = width;
    height_ = height;
    return {};
}

std::expected<void, std::string> GPURenderer::draw(SDL_GPUCommandBuffer* commands, const FrameOps& frame,
                                                   std::span<const LayerMark> layers) {
    auto recorded = record(commands, frame, layers);
    if (!recorded) {
        // Which textures the frame left behind is unknown: the recorder
        // uploads again each picture a later frame reads.
        pictures_.clear();
    }

    return recorded;
}

std::expected<void, std::string> GPURenderer::record(SDL_GPUCommandBuffer* commands, const FrameOps& frame,
                                                     std::span<const LayerMark> layers) {
    if (!reads_held(frame)) {
        return std::unexpected("an op reads a texture the GPU does not hold");
    }

    if (auto uploaded = upload(commands, frame); !uploaded) {
        return uploaded;
    }

    wh::sdl::RenderPass pass = begin_pass(commands, true);
    if (!pass) {
        return std::unexpected(last_error());
    }

    Layer layer = Layer::BACK;
    auto next_mark = layers.begin();
    const std::vector<UnderCopy> copies = plan_under_copies(frame.ops, width_, height_);
    auto next_copy = copies.begin();
    std::int32_t next_pixel = 0;
    const auto draw_picture = [&](const renderer::ClipRect& area, const BlitUniforms& uniforms, const Picture& picture,
                                  const Picture& table) {
        SDL_GPUTexture* under = under_.get();
        const std::array<SDL_GPUBuffer*, 2> buffers{picture.bytes.get(), table.bytes.get()};
        SDL_BindGPUGraphicsPipeline(pass.get(), blit_pipelines_.drawing(layer));
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, &under, 1);
        SDL_BindGPUFragmentStorageBuffers(pass.get(), 0, buffers.data(), static_cast<std::uint32_t>(buffers.size()));
        push_quad(commands, area, 0, layer);
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    };

    for (std::size_t index = 0; index < frame.ops.size(); ++index) {
        if (next_copy != copies.end() && next_copy->before == index) {
            pass.reset();
            if (auto copied = copy_under(commands, next_copy->areas); !copied) {
                return copied;
            }

            ++next_copy;
            pass = begin_pass(commands, false);
            if (!pass) {
                return std::unexpected(last_error());
            }
        }

        for (; next_mark != layers.end() && next_mark->first_op <= index; ++next_mark) {
            layer = next_mark->layer;
        }

        const Op& op = frame.ops[index];
        if (const auto* fill = std::get_if<Fill>(&op)) {
            SDL_BindGPUGraphicsPipeline(pass.get(), fill_pipelines_.drawing(layer));
            push_quad(commands, fill->area, 0, layer);
            const FillUniforms uniforms{.fill = {fill->colour, 0, 0, 0}};
            SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
            SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
            continue;
        }

        if (const auto* run = std::get_if<Pixels>(&op)) {
            if (run->pixels.empty()) {
                continue;
            }

            SDL_GPUBuffer* records = pixel_records_.get();
            SDL_BindGPUGraphicsPipeline(pass.get(), pixel_pipelines_.drawing(layer));
            SDL_BindGPUVertexStorageBuffers(pass.get(), 0, &records, 1);
            push_quad(commands, {}, next_pixel, layer);
            SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, static_cast<std::uint32_t>(run->pixels.size()), 0, 0);
            next_pixel += static_cast<std::int32_t>(run->pixels.size());
            continue;
        }

        if (const auto* blit = std::get_if<Blit>(&op)) {
            const Picture& source = pictures_.at(blit->source);
            const Picture& table = blit->table ? pictures_.at(*blit->table) : source;
            draw_picture(blit->area, blit_uniforms(*blit, source.shape), source, table);
            continue;
        }

        const auto& dither = std::get<Dither>(op);
        const Picture& source = pictures_.at(dither.source);
        draw_picture(dither.area, dither_uniforms(dither, source.shape), source, source);
    }

    pass.reset();
    for (const TextureId id : frame.retired) {
        pictures_.erase(id);
    }

    return {};
}

bool GPURenderer::reads_held(const FrameOps& frame) const {
    const auto held = [&](TextureId id) {
        return pictures_.contains(id) || std::ranges::contains(frame.textures, id, &Texture::id);
    };

    return std::ranges::all_of(frame.ops, [&](const Op& op) {
        if (const auto* blit = std::get_if<Blit>(&op)) {
            return held(blit->source) && (!blit->table || held(*blit->table));
        }

        if (const auto* dither = std::get_if<Dither>(&op)) {
            return held(dither->source);
        }

        return true;
    });
}

std::expected<void, std::string> GPURenderer::upload(SDL_GPUCommandBuffer* commands, const FrameOps& frame) {
    std::vector<PixelRecord> records;
    for (const Op& op : frame.ops) {
        if (const auto* run = std::get_if<Pixels>(&op)) {
            for (const Pixel& pixel : run->pixels) {
                records.push_back({pixel.x, pixel.y, pixel.colour, 0});
            }
        }
    }

    // One transfer: the pixel records, then each new texture's bytes from a
    // whole word on.
    const auto record_bytes = std::as_bytes(std::span(records));
    std::vector<std::byte> staged(record_bytes.begin(), record_bytes.end());
    std::vector<std::size_t> offsets;
    for (const Texture& texture : frame.textures) {
        offsets.push_back(staged.size());
        const auto bytes = std::as_bytes(std::span(texture.pixels));
        staged.insert(staged.end(), bytes.begin(), bytes.end());
        staged.resize(offsets.back() + padded(bytes.size()));
    }

    if (staged.empty()) {
        return {};
    }

    const auto records_size = static_cast<std::uint32_t>(record_bytes.size());
    if (records_size > pixel_records_size_) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        info.size = records_size;
        pixel_records_.reset(SDL_CreateGPUBuffer(device_, &info));
        pixel_records_size_ = pixel_records_ ? records_size : 0;
        if (!pixel_records_) {
            return std::unexpected(last_error());
        }
    }

    // Held only once their upload is recorded.
    std::vector<Picture> made;
    for (const Texture& texture : frame.textures) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        info.size = static_cast<std::uint32_t>(padded(texture.pixels.size()));
        Picture& picture =
            made.emplace_back(Picture{.bytes = {SDL_CreateGPUBuffer(device_, &info), {.device = device_}},
                                      .shape = {texture.stride, texture.width, texture.height,
                                                static_cast<std::int32_t>(texture.pixels.size())}});
        if (!picture.bytes) {
            return std::unexpected(last_error());
        }
    }

    const auto staged_size = static_cast<std::uint32_t>(staged.size());
    if (staged_size > transfer_size_) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = staged_size;
        transfer_.reset(SDL_CreateGPUTransferBuffer(device_, &info));
        transfer_size_ = transfer_ ? staged_size : 0;
        if (!transfer_) {
            return std::unexpected(last_error());
        }
    }

    // An earlier frame's upload may still read it: cycling gives this frame
    // fresh memory.
    void* mapped = SDL_MapGPUTransferBuffer(device_, transfer_.get(), true);
    if (mapped == nullptr) {
        return std::unexpected(last_error());
    }

    std::memcpy(mapped, staged.data(), staged.size());
    SDL_UnmapGPUTransferBuffer(device_, transfer_.get());
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    // An earlier frame's commands may still read the records: cycling gives
    // this frame fresh memory.
    if (records_size > 0) {
        const SDL_GPUTransferBufferLocation from{.transfer_buffer = transfer_.get(), .offset = 0};
        const SDL_GPUBufferRegion to{.buffer = pixel_records_.get(), .offset = 0, .size = records_size};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
    }

    for (std::size_t index = 0; index < frame.textures.size(); ++index) {
        const SDL_GPUTransferBufferLocation from{.transfer_buffer = transfer_.get(),
                                                 .offset = static_cast<std::uint32_t>(offsets[index])};
        const SDL_GPUBufferRegion to{.buffer = made[index].bytes.get(),
                                     .offset = 0,
                                     .size = static_cast<std::uint32_t>(padded(frame.textures[index].pixels.size()))};
        SDL_UploadToGPUBuffer(copy, &from, &to, false);
    }

    SDL_EndGPUCopyPass(copy);
    for (std::size_t index = 0; index < frame.textures.size(); ++index) {
        pictures_.insert_or_assign(frame.textures[index].id, std::move(made[index]));
    }

    return {};
}

wh::sdl::RenderPass GPURenderer::begin_pass(SDL_GPUCommandBuffer* commands, bool first) const {
    std::array<SDL_GPUColorTargetInfo, OP_TARGETS> targets{};
    const std::array<SDL_GPUTexture*, OP_TARGETS> textures{target_.get(), layers_.get(), casts_.get()};
    for (std::size_t index = 0; index < OP_TARGETS; ++index) {
        targets.at(index).texture = textures.at(index);
        targets.at(index).load_op = SDL_GPU_LOADOP_LOAD;
        targets.at(index).store_op = SDL_GPU_STOREOP_STORE;
    }

    if (first) {
        targets.at(CASTS_TARGET).load_op = SDL_GPU_LOADOP_CLEAR;
    }

    return wh::sdl::RenderPass(SDL_BeginGPURenderPass(commands, targets.data(), OP_TARGETS, nullptr));
}

std::expected<void, std::string> GPURenderer::copy_under(SDL_GPUCommandBuffer* commands,
                                                         std::span<const renderer::ClipRect> areas) {
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    for (const renderer::ClipRect& area : areas) {
        SDL_GPUTextureLocation from{};
        from.texture = target_.get();
        from.x = static_cast<std::uint32_t>(area.left);
        from.y = static_cast<std::uint32_t>(area.top);
        SDL_GPUTextureLocation to = from;
        to.texture = under_.get();
        SDL_CopyGPUTextureToTexture(copy, &from, &to, static_cast<std::uint32_t>(columns(area)),
                                    static_cast<std::uint32_t>(rows(area)), 1, false);
    }

    SDL_EndGPUCopyPass(copy);
    return {};
}

void GPURenderer::push_quad(SDL_GPUCommandBuffer* commands, const renderer::ClipRect& area, std::int32_t first_pixel,
                            Layer layer) const {
    const QuadUniforms uniforms{.area = {area.left, area.top, area.right, area.bottom},
                                .target = {width_, height_, first_pixel, std::to_underlying(layer)}};
    SDL_PushGPUVertexUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
}

}  // namespace wh::gpu
