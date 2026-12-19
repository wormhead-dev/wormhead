// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/presenter.hh>

#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/sdl/messages.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace wh::gpu {

namespace {

using renderer::gpu::Blend;
using renderer::gpu::Bloom;
using renderer::gpu::DropShadow;
using renderer::gpu::EffectInputs;
using renderer::gpu::Light;
using renderer::gpu::Lighting;
using renderer::gpu::Particle;
using wh::sdl::GPUBuffer;
using wh::sdl::GPUPipeline;
using wh::sdl::GPUTexture;
using wh::sdl::GPUTransferBuffer;
using wh::sdl::last_error;

// present.hlsl's and resolve.hlsl's uniform blocks, as std140 and HLSL both
// lay them out: rows of four words.
constexpr std::size_t COLOURS_A_ROW = 4;
constexpr std::size_t PALETTE_ROWS = std::tuple_size_v<renderer::Palette> / COLOURS_A_ROW;
static_assert(PALETTE_ROWS * COLOURS_A_ROW == std::tuple_size_v<renderer::Palette>);

using PaletteRows = std::array<std::array<std::uint32_t, COLOURS_A_ROW>, PALETTE_ROWS>;

struct PresentUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
};

struct ResolveUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
    std::array<std::uint32_t, 4> light_rig{};
    std::array<std::uint32_t, 4> light_limits{};
    std::array<std::int32_t, 4> particle_count{};
    std::array<std::uint32_t, 4> fade{};
};

struct PresentImageUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
};

struct BloomSourceUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::uint32_t, 4> setting{};
};

struct BlurUniforms {
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> along{};
};

struct BloomUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::uint32_t, 4> setting{};
};

// The integer full-colour game image: 16 bits a channel, enough for the
// effects to come without clipping between them.
constexpr SDL_GPUTextureFormat GAME_IMAGE_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
constexpr SDL_GPUTextureUsageFlags GAME_IMAGE_USAGE =
    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
// The bloom's coarse grid: 32-bit channels, so bright sums cannot overflow.
constexpr SDL_GPUTextureFormat BLOOM_GRID_FORMAT = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT;
constexpr SDL_GPUTextureUsageFlags BLOOM_GRID_USAGE = GAME_IMAGE_USAGE;

constexpr std::uint32_t WHOLE_COLOUR = 256;
constexpr std::uint32_t GREEN_SHIFT = 8;
constexpr std::uint32_t BLUE_SHIFT = 16;

// The layer values present.hlsl and resolve.hlsl read.
static_assert(std::to_underlying(renderer::gpu::Layer::BACK) == 0);
static_assert(std::to_underlying(renderer::gpu::Layer::WATER_SHADOW) == 4);

constexpr assets::Rgb BLACK{.red = 0, .green = 0, .blue = 0};
constexpr assets::Rgb WHITE{.red = 0xFF, .green = 0xFF, .blue = 0xFF};

// The shader writes every pixel of the place, so a clear index takes two
// draws of it, put together with the screen. The first multiplies the screen
// by white under the clear pixels and by black under the others; the second
// adds black to the clear pixels and their colours to the others. Neither
// changes the screen's alpha.
constexpr SDL_GPUColorTargetBlendState blend(SDL_GPUBlendFactor source, SDL_GPUBlendFactor screen) {
    SDL_GPUColorTargetBlendState state{};
    state.enable_blend = true;
    state.src_color_blendfactor = source;
    state.dst_color_blendfactor = screen;
    state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return state;
}

constexpr SDL_GPUColorTargetBlendState COVER = blend(SDL_GPU_BLENDFACTOR_DST_COLOR, SDL_GPU_BLENDFACTOR_ZERO);
constexpr SDL_GPUColorTargetBlendState ADD = blend(SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE);

PaletteRows palette_rows(const renderer::Palette& palette) {
    PaletteRows rows{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const assets::Rgb& colour = palette[index];
        rows.at(index / COLOURS_A_ROW).at(index % COLOURS_A_ROW) =
            static_cast<std::uint32_t>(colour.red) | (static_cast<std::uint32_t>(colour.green) << GREEN_SHIFT) |
            (static_cast<std::uint32_t>(colour.blue) << BLUE_SHIFT);
    }

    return rows;
}

// The fragment uniforms that show a `width` by `height` target through
// `palette` over `place`, with `shadow` if there is one.
PresentUniforms present_uniforms(const renderer::ClipRect& place, std::int32_t width, std::int32_t height,
                                 const renderer::Palette& palette, const std::optional<DropShadow>& shadow) {
    PresentUniforms uniforms{
        .shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
        .image = {width, height, 0, 0},
        .palette = palette_rows(palette),
    };
    if (shadow) {
        uniforms.shadow = {shadow->right, shadow->down, static_cast<std::int32_t>(std::min(shadow->kept, WHOLE_COLOUR)),
                           1};
    }

    return uniforms;
}

// The resolve pass's uniforms: the game image's size, the drop shadow and
// the palette.
ResolveUniforms resolve_uniforms(std::int32_t width, std::int32_t height, const renderer::Palette& palette,
                                 const std::optional<DropShadow>& shadow) {
    ResolveUniforms uniforms{
        .image = {width, height, 0, 0},
        .palette = palette_rows(palette),
    };
    if (shadow) {
        uniforms.shadow = {shadow->right, shadow->down, static_cast<std::int32_t>(std::min(shadow->kept, WHOLE_COLOUR)),
                           1};
    }

    return uniforms;
}

// The full-colour present pass's uniforms: the placed rectangle and the game
// image's size.
PresentImageUniforms present_image_uniforms(const renderer::ClipRect& place, std::int32_t width, std::int32_t height) {
    return {.shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
            .image = {width, height, 0, 0}};
}

std::int64_t floor_div(std::int64_t dividend, std::int64_t divisor) {
    return dividend >= 0 ? dividend / divisor : -((-dividend + divisor - 1) / divisor);
}

// The resolve pass's lighting uniforms: the ambient light, the background's
// share, and how many lights are uploaded to the light storage buffer.
void light_uniforms(ResolveUniforms& resolving, const Lighting& lighting, std::span<const Light> lights) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t BRIGHTEST = 1024;
    const std::size_t shown = std::min(lights.size(), renderer::gpu::MOST_LIGHTS);
    resolving.light_rig = {std::clamp(lighting.ambient.at(0), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::clamp(lighting.ambient.at(1), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::clamp(lighting.ambient.at(2), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::min(lighting.back_share, WHOLE)};
    resolving.light_limits = {std::clamp(lighting.most, WHOLE, BRIGHTEST), static_cast<std::uint32_t>(shown), 1, 0};
}

struct LightBuffer {
    std::size_t count = 0;
    std::uint32_t records_offset = 0;  // bytes
};

// The light storage buffer: a tile grid of 64-by-64 pixel tiles, each tile's
// header giving its first entry and count in a flat list of light indexes,
// then the light records themselves, four words each: the centre's x and y
// (held to +-LIGHT_CENTRE_BOUND), the radius in the low 16 bits and strength
// in the high 16 bits, and the colour, red in the low byte, then green and
// blue. The shader reads only the tile of the pixel it resolves, so distant
// lights cost nothing per pixel.
LightBuffer build_light_buffer(std::span<const Light> lights, std::int32_t width, std::int32_t height,
                               std::vector<std::uint32_t>& words) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 64;
    const std::span<const Light> drawn = lights.first(std::min(lights.size(), renderer::gpu::MOST_LIGHTS));
    words.clear();
    if (drawn.empty() || width <= 0 || height <= 0) {
        return {};
    }

    const std::size_t count = drawn.size();
    const std::int32_t tiles_x = (width + TILE - 1) / TILE;
    const std::int32_t tiles_y = (height + TILE - 1) / TILE;
    const auto tile_count = static_cast<std::size_t>(tiles_x) * static_cast<std::size_t>(tiles_y);
    std::vector<std::uint32_t> records(count * 4);

    struct TileSpan {
        std::int32_t first_x = 1;
        std::int32_t last_x = 0;
        std::int32_t first_y = 1;
        std::int32_t last_y = 0;
    };

    std::vector<TileSpan> spans(count);
    std::vector<std::uint32_t> tile_counts(tile_count, 0);

    const auto tile_range = [](std::int32_t centre, std::int32_t radius, std::int32_t side, std::int32_t tiles) {
        if (radius <= 0) {
            return std::pair{1, 0};
        }

        const std::int64_t low_pixel = static_cast<std::int64_t>(centre) - radius;
        const std::int64_t high_pixel = static_cast<std::int64_t>(centre) + radius;
        if (high_pixel < 0 || low_pixel >= side) {
            return std::pair{1, 0};
        }

        const auto clamp_tile = [tiles](std::int64_t pixel) {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(floor_div(pixel, TILE), 0, tiles - 1));
        };
        return std::pair{clamp_tile(low_pixel), clamp_tile(high_pixel)};
    };

    for (std::size_t index = 0; index < count; ++index) {
        const Light& light = drawn[index];
        const auto x = static_cast<std::int32_t>(
            std::clamp(light.x, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto y = static_cast<std::int32_t>(
            std::clamp(light.y, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND));
        const auto radius = static_cast<std::int32_t>(std::clamp(light.radius, 0, renderer::gpu::MOST_LIGHT_RADIUS));
        const std::uint32_t strength = std::min(light.strength, WHOLE);
        const std::size_t at = index * 4;
        records.at(at) = static_cast<std::uint32_t>(x);
        records.at(at + 1) = static_cast<std::uint32_t>(y);
        records.at(at + 2) = static_cast<std::uint32_t>(radius) | (strength << STRENGTH_SHIFT);
        records.at(at + 3) = std::uint32_t{light.colour.red} | (std::uint32_t{light.colour.green} << GREEN_SHIFT) |
                             (std::uint32_t{light.colour.blue} << BLUE_SHIFT);

        const auto [first_x, last_x] = tile_range(x, radius, width, tiles_x);
        const auto [first_y, last_y] = tile_range(y, radius, height, tiles_y);
        spans.at(index) = {.first_x = first_x, .last_x = last_x, .first_y = first_y, .last_y = last_y};
        for (std::int32_t tile_y = first_y; tile_y <= last_y; ++tile_y) {
            for (std::int32_t tile_x = first_x; tile_x <= last_x; ++tile_x) {
                ++tile_counts.at(static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                 static_cast<std::size_t>(tile_x));
            }
        }
    }

    std::vector<std::uint32_t> starts(tile_count, 0);
    std::uint32_t total_entries = 0;
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        starts.at(tile) = total_entries;
        total_entries += tile_counts.at(tile);
    }

    std::vector<std::uint32_t> cursor = starts;
    std::vector<std::uint32_t> entries(total_entries);
    for (std::size_t index = 0; index < count; ++index) {
        const TileSpan& span = spans.at(index);
        for (std::int32_t tile_y = span.first_y; tile_y <= span.last_y; ++tile_y) {
            for (std::int32_t tile_x = span.first_x; tile_x <= span.last_x; ++tile_x) {
                const std::size_t tile = static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                         static_cast<std::size_t>(tile_x);
                entries.at(cursor.at(tile)++) = static_cast<std::uint32_t>(index);
            }
        }
    }

    const std::size_t header_words = tile_count * 4;
    const std::size_t records_word_offset = ((header_words + entries.size() + 3) / 4) * 4;
    words.assign(records_word_offset + records.size(), 0);
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        words.at(tile * 4) = starts.at(tile);
        words.at(tile * 4 + 1) = tile_counts.at(tile);
    }

    std::copy(entries.begin(), entries.end(), words.begin() + static_cast<std::ptrdiff_t>(header_words));
    std::copy(records.begin(), records.end(), words.begin() + static_cast<std::ptrdiff_t>(records_word_offset));
    return {.count = count, .records_offset = static_cast<std::uint32_t>(records_word_offset * 4)};
}

// Uploads `words` into `buffer`, growing it and `transfer` as needed.
std::expected<void, std::string> upload_words(SDL_GPUDevice* device, SDL_GPUCommandBuffer* commands,
                                              std::span<const std::uint32_t> words, GPUBuffer& buffer,
                                              std::uint32_t& buffer_size, GPUTransferBuffer& transfer,
                                              std::uint32_t& transfer_size,
                                              decltype(&SDL_CreateGPUBuffer) create_buffer) {
    if (words.empty()) {
        return {};
    }

    const auto bytes_size = static_cast<std::uint32_t>(words.size() * sizeof(std::uint32_t));
    if (bytes_size > buffer_size) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        info.size = bytes_size;
        buffer.reset(create_buffer(device, &info));
        buffer_size = buffer ? bytes_size : 0;
        if (!buffer) {
            return std::unexpected(last_error());
        }
    }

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

    std::memcpy(mapped, words.data(), bytes_size);
    SDL_UnmapGPUTransferBuffer(device, transfer.get());
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    const SDL_GPUTransferBufferLocation from{.transfer_buffer = transfer.get(), .offset = 0};
    const SDL_GPUBufferRegion to{.buffer = buffer.get(), .offset = 0, .size = bytes_size};
    SDL_UploadToGPUBuffer(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    return {};
}

// The resolve pass's particle storage buffer: a tile grid of 16-by-16 pixel
// tiles, each tile's header giving its first entry and count in a flat list of
// particle records, then the records themselves. Held to the specification's
// limits, one 16-byte record each. The shader reads only the tile of the pixel
// it resolves, and never loops over particles that cannot cover it.
struct ParticleBuffer {
    std::size_t count = 0;
    std::uint32_t records_offset = 0;  // bytes
};

ParticleBuffer build_particle_buffer(std::span<const Particle> particles, std::int32_t width, std::int32_t height,
                                     std::vector<std::uint32_t>& words) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t BLEND_SHIFT = 8;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    constexpr std::int32_t TILE = 16;
    const std::span<const Particle> drawn = particles.first(std::min(particles.size(), renderer::gpu::MOST_PARTICLES));
    words.clear();
    if (drawn.empty() || width <= 0 || height <= 0) {
        return {};
    }

    const std::size_t count = drawn.size();
    const std::int32_t tiles_x = (width + TILE - 1) / TILE;
    const std::int32_t tiles_y = (height + TILE - 1) / TILE;
    const auto tile_count = static_cast<std::size_t>(tiles_x) * static_cast<std::size_t>(tiles_y);
    std::vector<std::uint32_t> records(count * 4);

    struct TileSpan {
        std::int32_t first_x = 1;
        std::int32_t last_x = 0;
        std::int32_t first_y = 1;
        std::int32_t last_y = 0;
    };

    std::vector<TileSpan> spans(count);
    std::vector<std::uint32_t> tile_counts(tile_count, 0);

    const auto tile_range = [](std::int32_t centre, std::int32_t radius, std::int32_t side, std::int32_t tiles) {
        const std::int64_t reach = static_cast<std::int64_t>(radius) * 16;
        const std::int64_t low_pixel = floor_div(static_cast<std::int64_t>(centre) - reach - 8, 16) - 1;
        const std::int64_t high_pixel = floor_div(static_cast<std::int64_t>(centre) + reach + 8, 16) + 1;
        if (high_pixel < 0 || low_pixel >= side) {
            return std::pair{1, 0};
        }

        const auto clamp_tile = [tiles](std::int64_t pixel) {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(floor_div(pixel, TILE), 0, tiles - 1));
        };
        return std::pair{clamp_tile(low_pixel), clamp_tile(high_pixel)};
    };

    for (std::size_t index = 0; index < count; ++index) {
        const Particle& particle = drawn[index];
        const auto radius =
            static_cast<std::uint32_t>(std::clamp(particle.radius, 1, renderer::gpu::MOST_PARTICLE_RADIUS));
        const std::int32_t centre_x =
            std::clamp(particle.x, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND);
        const std::int32_t centre_y =
            std::clamp(particle.y, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND);
        const std::uint32_t blend = particle.blend == Blend::ADD ? 1U : 0U;
        const std::size_t at = index * 4;
        records.at(at) = static_cast<std::uint32_t>(centre_x);
        records.at(at + 1) = static_cast<std::uint32_t>(centre_y);
        records.at(at + 2) = radius | (blend << BLEND_SHIFT) | (std::min(particle.strength, WHOLE) << STRENGTH_SHIFT);
        records.at(at + 3) = std::uint32_t{particle.colour.red} |
                             (std::uint32_t{particle.colour.green} << GREEN_SHIFT) |
                             (std::uint32_t{particle.colour.blue} << BLUE_SHIFT);

        const auto [first_x, last_x] = tile_range(centre_x, static_cast<std::int32_t>(radius), width, tiles_x);
        const auto [first_y, last_y] = tile_range(centre_y, static_cast<std::int32_t>(radius), height, tiles_y);
        spans.at(index) = {.first_x = first_x, .last_x = last_x, .first_y = first_y, .last_y = last_y};
        for (std::int32_t tile_y = first_y; tile_y <= last_y; ++tile_y) {
            for (std::int32_t tile_x = first_x; tile_x <= last_x; ++tile_x) {
                ++tile_counts.at(static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                 static_cast<std::size_t>(tile_x));
            }
        }
    }

    std::vector<std::uint32_t> starts(tile_count, 0);
    std::uint32_t total_entries = 0;
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        starts.at(tile) = total_entries;
        total_entries += tile_counts.at(tile);
    }

    std::vector<std::uint32_t> cursor = starts;
    std::vector<std::uint32_t> entries(total_entries);
    for (std::size_t index = 0; index < count; ++index) {
        const TileSpan& span = spans.at(index);
        for (std::int32_t tile_y = span.first_y; tile_y <= span.last_y; ++tile_y) {
            for (std::int32_t tile_x = span.first_x; tile_x <= span.last_x; ++tile_x) {
                const std::size_t tile = static_cast<std::size_t>(tile_y) * static_cast<std::size_t>(tiles_x) +
                                         static_cast<std::size_t>(tile_x);
                entries.at(cursor.at(tile)++) = static_cast<std::uint32_t>(index);
            }
        }
    }

    const std::size_t header_words = tile_count * 4;
    const std::size_t records_word_offset = ((header_words + entries.size() + 3) / 4) * 4;
    words.assign(records_word_offset + records.size(), 0);
    for (std::size_t tile = 0; tile < tile_count; ++tile) {
        words.at(tile * 4) = starts.at(tile);
        words.at(tile * 4 + 1) = tile_counts.at(tile);
    }

    std::copy(entries.begin(), entries.end(), words.begin() + static_cast<std::ptrdiff_t>(header_words));
    std::copy(records.begin(), records.end(), words.begin() + static_cast<std::ptrdiff_t>(records_word_offset));
    return {.count = count, .records_offset = static_cast<std::uint32_t>(records_word_offset * 4)};
}

// The bloom's settings held to the specification's limits.
Bloom effective_bloom(const Bloom& given) {
    return {.threshold = std::min(given.threshold, renderer::gpu::MOST_BLOOM_THRESHOLD),
            .cell = std::clamp(given.cell, 1, renderer::gpu::MOST_BLOOM_CELL),
            .radius = std::clamp(given.radius, 0, renderer::gpu::MOST_GLOW_RADIUS),
            .strength = std::min(given.strength, renderer::gpu::MOST_BLOOM_STRENGTH)};
}

// The bloom source pass's uniforms: the game image's size, the grid's shape
// and the threshold.
BloomSourceUniforms bloom_source_uniforms(std::int32_t width, std::int32_t height, std::int32_t columns,
                                          std::int32_t rows, const Bloom& bloom) {
    return {
        .image = {width, height, 0, 0}, .grid = {columns, rows, bloom.cell, 0}, .setting = {bloom.threshold, 0, 0, 0}};
}

// One blur pass's uniforms: the grid's shape, the radius and the axis.
BlurUniforms blur_uniforms(std::int32_t columns, std::int32_t rows, std::int32_t radius, bool across) {
    return {.grid = {columns, rows, 0, 0}, .along = {radius, across ? 1 : 0, 0, 0}};
}

// The bloom add-back pass's uniforms: the game image's size, the grid's shape
// and the strength.
BloomUniforms bloom_uniforms(std::int32_t width, std::int32_t height, std::int32_t columns, std::int32_t rows,
                             const Bloom& bloom) {
    return {
        .image = {width, height, 0, 0}, .grid = {columns, rows, bloom.cell, 0}, .setting = {bloom.strength, 0, 0, 0}};
}

}  // namespace

std::expected<Presenter, std::string> Presenter::create(const wh::sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                        std::optional<std::uint8_t> clear) {
    // The shader writes the palette's colours as they are: an sRGB, a 10-bit
    // or a floating point screen would show other colours.
    if (format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM && format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) {
        return std::unexpected("the screen's format shows other colours than the palette's");
    }

    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET)) {
        return std::unexpected("the GPU cannot draw into the screen's format");
    }

    GPUPipeline pipeline =
        make_pipeline(gpu, shaders::QUAD_VS, shaders::PRESENT_PS, format, clear ? ADD : SDL_GPUColorTargetBlendState{});
    if (!pipeline) {
        return std::unexpected(last_error());
    }

    GPUPipeline cover{nullptr, {.device = gpu}};
    if (clear) {
        cover = make_pipeline(gpu, shaders::QUAD_VS, shaders::PRESENT_PS, format, COVER);
        if (!cover) {
            return std::unexpected(last_error());
        }
    }

    // The full-colour path's pipelines are made on the first resolved draw,
    // so a CPU picture does not need the integer game image's format.
    Presenter made(gpu, std::move(pipeline), std::move(cover), clear);
    made.format_ = format;
    return made;
}

std::expected<void, std::string> Presenter::ensure_resolve() const {
    if (resolve_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, GAME_IMAGE_FORMAT, SDL_GPU_TEXTURETYPE_2D, GAME_IMAGE_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the integer game image");
    }

    GPUPipeline resolve = make_pipeline(device_, shaders::QUAD_VS, shaders::RESOLVE_PS, GAME_IMAGE_FORMAT);
    if (!resolve) {
        return std::unexpected(last_error());
    }

    GPUPipeline present_image = make_pipeline(device_, shaders::QUAD_VS, shaders::PRESENT_IMAGE_PS, format_);
    if (!present_image) {
        return std::unexpected(last_error());
    }

    SDL_GPUBufferCreateInfo buffer_info{};
    buffer_info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    buffer_info.size = static_cast<std::uint32_t>(sizeof(std::uint32_t));
    GPUBuffer empty(SDL_CreateGPUBuffer(device_, &buffer_info), {.device = device_});
    if (!empty) {
        return std::unexpected(last_error());
    }

    resolve_ = std::move(resolve);
    present_image_ = std::move(present_image);
    empty_ = std::move(empty);
    return {};
}

std::expected<void, std::string> Presenter::ensure_bloom() const {
    if (bloom_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, BLOOM_GRID_FORMAT, SDL_GPU_TEXTURETYPE_2D, BLOOM_GRID_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the bloom grid");
    }

    GPUPipeline source = make_pipeline(device_, shaders::QUAD_VS, shaders::BLOOM_SOURCE_PS, BLOOM_GRID_FORMAT);
    if (!source) {
        return std::unexpected(last_error());
    }

    GPUPipeline blur = make_pipeline(device_, shaders::QUAD_VS, shaders::BLUR_PS, BLOOM_GRID_FORMAT);
    if (!blur) {
        return std::unexpected(last_error());
    }

    GPUPipeline bloom = make_pipeline(device_, shaders::QUAD_VS, shaders::BLOOM_PS, GAME_IMAGE_FORMAT);
    if (!bloom) {
        return std::unexpected(last_error());
    }

    bloom_source_ = std::move(source);
    blur_ = std::move(blur);
    bloom_ = std::move(bloom);
    return {};
}

std::expected<void, std::string> Presenter::fit_image(std::int32_t width, std::int32_t height, bool bloom) const {
    const bool fits = image_ && image_width_ == width && image_height_ == height;
    if (fits && (!bloom || bloomed_)) {
        return {};
    }

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = GAME_IMAGE_FORMAT;
    info.usage = GAME_IMAGE_USAGE;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    if (!fits) {
        GPUTexture made(SDL_CreateGPUTexture(device_, &info), {.device = device_});
        if (!made) {
            return std::unexpected(last_error());
        }

        image_ = std::move(made);
        image_width_ = width;
        image_height_ = height;
        bloomed_.reset();
    }

    if (bloom) {
        GPUTexture made(SDL_CreateGPUTexture(device_, &info), {.device = device_});
        if (!made) {
            return std::unexpected(last_error());
        }

        bloomed_ = std::move(made);
    }
    return {};
}

std::expected<void, std::string> Presenter::fit_grid(std::int32_t columns, std::int32_t rows) const {
    if (grid_ && grid_width_ == columns && grid_height_ == rows) {
        return {};
    }

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = BLOOM_GRID_FORMAT;
    info.usage = BLOOM_GRID_USAGE;
    info.width = static_cast<std::uint32_t>(columns);
    info.height = static_cast<std::uint32_t>(rows);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    GPUTexture made_grid(SDL_CreateGPUTexture(device_, &info), {.device = device_});
    if (!made_grid) {
        return std::unexpected(last_error());
    }

    GPUTexture made_other(SDL_CreateGPUTexture(device_, &info), {.device = device_});
    if (!made_other) {
        return std::unexpected(last_error());
    }

    grid_ = std::move(made_grid);
    grid_other_ = std::move(made_other);
    grid_width_ = columns;
    grid_height_ = rows;
    return {};
}

std::expected<void, std::string> Presenter::draw(SDL_GPUCommandBuffer* commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const GPURenderer& renderer,
                                                 const renderer::Palette& palette, const FrameEffects& effects) const {
    if (screen.texture == nullptr || place.right <= place.left || place.bottom <= place.top) {
        return {};
    }

    const std::int32_t width = renderer.width();
    const std::int32_t height = renderer.height();
    const auto direct = [&] {
        return draw_planes(
            commands, screen, place,
            {.textures = {renderer.indices(), renderer.layers(), renderer.casts()}, .width = width, .height = height},
            palette, effects.style.drop_shadow);
    };
    if (clear_ || resolve_error_) {
        return direct();
    }

    // A completed copy pass leaves the palette path usable even if the
    // next upload fails. Once a render pass starts, propagate errors.
    const auto fallback = [&](std::string reason) {
        resolve_error_ = std::move(reason);
        image_.reset();
        resolve_.reset();
        present_image_.reset();
        bloom_source_.reset();
        blur_.reset();
        bloom_.reset();
        bloomed_.reset();
        grid_.reset();
        grid_other_.reset();
        empty_.reset();
        light_words_.reset();
        light_transfer_.reset();
        particle_words_.reset();
        particle_transfer_.reset();
        return direct();
    };
    if (auto ready = ensure_resolve(); !ready) {
        return fallback(std::move(ready.error()));
    }
    const renderer::gpu::Style& style = effects.style;
    const std::optional<Bloom> look =
        style.bloom && style.bloom->strength != 0 ? std::optional(effective_bloom(*style.bloom)) : std::nullopt;
    if (auto fitted = fit_image(width, height, look.has_value()); !fitted) {
        return fallback(std::move(fitted.error()));
    }

    const std::int32_t columns = look ? renderer::gpu::grid_cells(width, look->cell) : 0;
    const std::int32_t rows = look ? renderer::gpu::grid_cells(height, look->cell) : 0;
    if (look) {
        if (auto ready = ensure_bloom(); !ready) {
            return fallback(std::move(ready.error()));
        }

        if (auto fitted = fit_grid(columns, rows); !fitted) {
            return fallback(std::move(fitted.error()));
        }
    }

    const EffectInputs empty;
    const EffectInputs& inputs = effects.inputs != nullptr ? *effects.inputs : empty;

    ResolveUniforms resolving = resolve_uniforms(width, height, palette, style.drop_shadow);
    resolving.image.at(2) = look ? 65535 : 255;
    constexpr std::int32_t WHOLE_FRACTION = 0x10000;
    resolving.fade = {static_cast<std::uint32_t>(std::clamp(inputs.fade.screen_flash, 0, WHOLE_FRACTION)),
                      static_cast<std::uint32_t>(std::clamp(inputs.fade.to_black, 0, WHOLE_FRACTION)), 0, 0};
    if (style.lighting) {
        light_uniforms(resolving, *style.lighting, inputs.lights);
        const LightBuffer lights = build_light_buffer(inputs.lights, width, height, light_upload_);
        resolving.light_limits.at(1) = static_cast<std::uint32_t>(lights.count);
        resolving.light_limits.at(3) = lights.records_offset;
        if (auto uploaded = upload_words(device_, commands, light_upload_, light_words_, light_words_size_,
                                         light_transfer_, light_transfer_size_, create_effect_buffer_);
            !uploaded) {
            return fallback(std::move(uploaded.error()));
        }
    }

    if (style.particles && !inputs.particles.empty()) {
        constexpr std::uint32_t WHOLE = 256;
        const ParticleBuffer particles = build_particle_buffer(inputs.particles, width, height, particle_upload_);
        if (particles.count != 0) {
            if (auto uploaded = upload_words(device_, commands, particle_upload_, particle_words_, particle_words_size_,
                                             particle_transfer_, particle_transfer_size_, create_effect_buffer_);
                !uploaded) {
                return fallback(std::move(uploaded.error()));
            }

            resolving.particle_count = {static_cast<std::int32_t>(particles.count),
                                        static_cast<std::int32_t>(std::min(style.particles->strength, WHOLE)),
                                        static_cast<std::int32_t>(particles.records_offset), 0};
        }
    }

    // A whole-target pass whose quad draws over every pixel it replaces.
    const auto draw_full = [&](SDL_GPUTexture* texture, const GPUPipeline& pipeline,
                               std::span<SDL_GPUTexture*> textures, std::int32_t target_width,
                               std::int32_t target_height, const auto& uniforms,
                               std::span<SDL_GPUBuffer*> buffers = {}) -> std::expected<void, std::string> {
        SDL_GPUColorTargetInfo target{};
        target.texture = texture;
        target.load_op = SDL_GPU_LOADOP_DONT_CARE;
        target.store_op = SDL_GPU_STOREOP_STORE;
        target.cycle = true;
        const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
        if (!pass) {
            return std::unexpected(last_error());
        }

        const QuadUniforms quad{.area = {0, 0, target_width, target_height},
                                .target = {target_width, target_height, 0, 0}};
        SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, textures.data(), static_cast<std::uint32_t>(textures.size()));
        if (!buffers.empty()) {
            SDL_BindGPUFragmentStorageBuffers(pass.get(), 0, buffers.data(),
                                              static_cast<std::uint32_t>(buffers.size()));
        }
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
        return {};
    };

    std::array<SDL_GPUTexture*, 3> planes{renderer.indices(), renderer.layers(), renderer.casts()};
    std::array<SDL_GPUBuffer*, 2> storage_buffers{
        resolving.particle_count.at(0) == 0 ? empty_.get() : particle_words_.get(),
        resolving.light_limits.at(1) == 0 ? empty_.get() : light_words_.get()};
    if (auto done = draw_full(image_.get(), resolve_, planes, width, height, resolving, storage_buffers); !done) {
        return done;
    }

    if (look) {
        std::array<SDL_GPUTexture*, 2> source_textures{image_.get(), renderer.layers()};
        if (auto done = draw_full(grid_.get(), bloom_source_, source_textures, columns, rows,
                                  bloom_source_uniforms(width, height, columns, rows, *look));
            !done) {
            return done;
        }

        std::array<SDL_GPUTexture*, 1> across_source{grid_.get()};
        if (auto done = draw_full(grid_other_.get(), blur_, across_source, columns, rows,
                                  blur_uniforms(columns, rows, look->radius, true));
            !done) {
            return done;
        }

        std::array<SDL_GPUTexture*, 1> down_source{grid_other_.get()};
        if (auto done = draw_full(grid_.get(), blur_, down_source, columns, rows,
                                  blur_uniforms(columns, rows, look->radius, false));
            !done) {
            return done;
        }

        std::array<SDL_GPUTexture*, 3> add_textures{image_.get(), renderer.layers(), grid_.get()};
        if (auto done = draw_full(bloomed_.get(), bloom_, add_textures, width, height,
                                  bloom_uniforms(width, height, columns, rows, *look));
            !done) {
            return done;
        }
    }

    {
        SDL_GPUColorTargetInfo target{};
        target.texture = screen.texture;
        target.load_op = SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
        if (!pass) {
            return std::unexpected(last_error());
        }

        const QuadUniforms quad{
            .area = {place.left, place.top, place.right, place.bottom},
            .target = {static_cast<std::int32_t>(screen.width), static_cast<std::int32_t>(screen.height), 0, 0}};
        const PresentImageUniforms uniforms = present_image_uniforms(place, width, height);
        SDL_GPUTexture* picture = look ? bloomed_.get() : image_.get();
        SDL_BindGPUGraphicsPipeline(pass.get(), present_image_.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, &picture, 1);
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    }

    return {};
}

std::expected<void, std::string> Presenter::draw(SDL_GPUCommandBuffer* commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const CPUPicture& picture,
                                                 const renderer::Palette& palette) const {
    // Without a shadow the shader reads no layer and no cast, but each of
    // its textures needs one bound.
    SDL_GPUTexture* indices = picture.indices();
    return draw_planes(commands, screen, place,
                       {.textures = {indices, indices, indices}, .width = picture.width(), .height = picture.height()},
                       palette, std::nullopt);
}

std::expected<void, std::string> Presenter::draw_planes(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const Planes& planes,
                                                        const renderer::Palette& palette,
                                                        const std::optional<DropShadow>& shadow) const {
    if (screen.texture == nullptr || place.right <= place.left || place.bottom <= place.top) {
        return {};
    }

    SDL_GPUColorTargetInfo target{};
    target.texture = screen.texture;
    target.load_op = SDL_GPU_LOADOP_LOAD;
    target.store_op = SDL_GPU_STOREOP_STORE;
    const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
    if (!pass) {
        return std::unexpected(last_error());
    }

    const QuadUniforms quad{
        .area = {place.left, place.top, place.right, place.bottom},
        .target = {static_cast<std::int32_t>(screen.width), static_cast<std::int32_t>(screen.height), 0, 0}};
    const auto draw_through = [&](const GPUPipeline& pipeline, const renderer::Palette& colours,
                                  const std::optional<DropShadow>& shading) {
        const PresentUniforms uniforms = present_uniforms(place, planes.width, planes.height, colours, shading);
        SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, planes.textures.data(),
                                           static_cast<std::uint32_t>(planes.textures.size()));
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    };
    if (!clear_) {
        draw_through(pipeline_, palette, shadow);
        return {};
    }

    renderer::Palette cover;
    cover.fill(BLACK);
    cover.at(*clear_) = WHITE;
    // The cover's black and white are a mask: shading it would let part of
    // the screen through.
    draw_through(cover_, cover, std::nullopt);
    renderer::Palette colours = palette;
    colours.at(*clear_) = BLACK;
    draw_through(pipeline_, colours, shadow);
    return {};
}

}  // namespace wh::gpu
