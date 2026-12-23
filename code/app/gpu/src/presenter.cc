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
#include <limits>
#include <memory>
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
using renderer::gpu::SkyTerrain;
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

// The radiance cascades' uniform blocks, each a shader's cbuffer as rows of
// four words, as resolve.hlsl's are.
struct RcEmissionUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::uint32_t, 4> light_limits{};
};

struct RcSkyUniforms {
    std::array<std::int32_t, 4> grid{};    // cells across, cells down, cell side, 0
    std::array<std::int32_t, 4> map{};     // terrain map width, height, 0, 0
    std::array<std::int32_t, 4> anchor{};  // first map cell column, row, 0, 0
    std::array<std::int32_t, 4> tiles{};   // 4x4 tiles across, down, 16x16 tiles across, down
    std::array<std::int32_t, 4> flags{};   // whether the tile hierarchies are usable, 0, 0, 0
};

struct RcFloodUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> jump{};
};

struct RcOccupancyUniforms {
    std::array<std::int32_t, 4> source{};
};

struct RcRaysUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> cascade{};
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> layout{};
    std::array<std::int32_t, 4> clip{};
};

struct RcMergeUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> lower{};
    std::array<std::int32_t, 4> upper{};
    std::array<std::int32_t, 4> spacing{};
};

struct RcGatherUniforms {
    std::array<std::int32_t, 4> grid{};
    std::array<std::int32_t, 4> layout{};
};

struct RcResolveUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> probes{};
    std::array<std::uint32_t, 4> light_rig{};
    std::array<std::uint32_t, 4> light_limits{};
    std::array<std::int32_t, 4> particle_count{};
    std::array<std::uint32_t, 4> fade{};
    std::array<std::int32_t, 4> sky_grid{};    // cells across, cells down, cell side, 0
    std::array<std::int32_t, 4> sky_anchor{};  // map left, top at picture 0, first map cell column, row
    std::array<std::int32_t, 4> sky_map{};     // terrain map width, height, 0, 0
};

// The integer full-colour game image: 16 bits a channel, enough for the
// effects to come without clipping between them.
constexpr SDL_GPUTextureFormat GAME_IMAGE_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
constexpr SDL_GPUTextureUsageFlags GAME_IMAGE_USAGE =
    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
// The bloom's coarse grid: 32-bit channels, so bright sums cannot overflow.
constexpr SDL_GPUTextureFormat BLOOM_GRID_FORMAT = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT;
constexpr SDL_GPUTextureUsageFlags BLOOM_GRID_USAGE = GAME_IMAGE_USAGE;
// The radiance cascades' targets: half-precision floats, drawn and read as
// storage textures.
constexpr SDL_GPUTextureFormat RC_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
constexpr SDL_GPUTextureUsageFlags RC_USAGE = GAME_IMAGE_USAGE;
// The sky's visibility grid: an R8_UINT open-ray count (0..16) per cell.
constexpr SDL_GPUTextureFormat RC_SKY_FORMAT = SDL_GPU_TEXTUREFORMAT_R8_UINT;
constexpr SDL_GPUTextureUsageFlags RC_SKY_USAGE = GAME_IMAGE_USAGE;
// The radiance cascades' fixed quality: probes every 4 pixels in the nearest
// cascade, 8 rays a probe, and intervals of 4, 16, 64, 256 and 1024 pixels,
// each starting where the one before ends. The probes halve in each direction
// and the rays quadruple per cascade, so each cascade's atlas is the same
// size. The deepest interval reaches 1364 pixels, past the longest light's
// radius (MOST_LIGHT_RADIUS, 1024). All coordinates are the renderer target's
// pixels (the view or zoomed world picture) and its lights are in them too;
// running over a whole map needs map-sized index, layer and cast planes and
// map-space lights, with the resolve sampling each view pixel at the camera's
// map offset.
constexpr std::int32_t RC_PROBE_SPACING = 4;
constexpr std::int32_t RC_INTERVAL = 4;
constexpr std::int32_t RC_RAYS = 8;
constexpr std::int32_t RC_ATLAS_WIDTH = 1024;
constexpr std::int32_t RC_MOST_TEXTURE_SIDE = 16384;
// The cascades' own lighting rig: let lights rise past the ordinary rig's
// ceiling, and give the background at least this base share of them (the
// exposed backdrop opens further in rc_resolve), so the effect reads clearly
// against the ambient while the open world stays under the same sky.
// RC_MOST_LIGHT is the cascades' fixed channel ceiling, independent of the
// ordinary lighting's `most`.
constexpr std::uint32_t RC_BACK_SHARE = 192;
constexpr std::uint32_t RC_MOST_LIGHT = 768;
// The sky visibility grid's cells in pixels. Four-pixel cells keep diagonal
// edges and thin roofs sharp enough that the resolve pass's smooth cubic
// reconstruction shows no 8-pixel blocks. Caves, overhangs and pits dim the
// ambient of land and objects, never below the lighting's ambient floor.
constexpr std::int32_t RC_SKY_CELL = 4;
// A sky grid wider or taller than this many cells is too large to cache for
// the whole map, so the cache holds only the viewport's cells instead.
constexpr std::int32_t RC_MOST_SKY_SIDE = 2048;

constexpr std::uint32_t WHOLE_COLOUR = 256;
constexpr std::uint32_t MOST_LIGHT = 1024;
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

// A lighting's ambient light, in 256ths, and the background's share, held to
// the ranges lighting.hh gives them.
std::array<std::uint32_t, 4> lighting_rig(const Lighting& lighting) {
    return {std::clamp(lighting.ambient.at(0), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::clamp(lighting.ambient.at(1), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::clamp(lighting.ambient.at(2), renderer::gpu::LEAST_AMBIENT, WHOLE_COLOUR),
            std::min(lighting.back_share, WHOLE_COLOUR)};
}

// The most a channel takes, in 256ths.
std::uint32_t lighting_most(const Lighting& lighting) { return std::clamp(lighting.most, WHOLE_COLOUR, MOST_LIGHT); }

// The resolve pass's lighting uniforms: the ambient light, the background's
// share, and how many lights are uploaded to the light storage buffer.
void light_uniforms(ResolveUniforms& resolving, const Lighting& lighting, std::span<const Light> lights) {
    const std::size_t shown = std::min(lights.size(), renderer::gpu::MOST_LIGHTS);
    resolving.light_rig = lighting_rig(lighting);
    resolving.light_limits = {lighting_most(lighting), static_cast<std::uint32_t>(shown), 1, 0};
}

// One cascade's derived shape: its interval, probe spacing, grid and atlas.
struct RcCascade {
    std::int32_t spacing = 0;
    std::int32_t start = 0;
    std::int32_t end = 0;
    std::int32_t rays = 0;
    std::int32_t probes_x = 0;
    std::int32_t probes_y = 0;
    std::int32_t atlas_width = 0;
    std::int32_t atlas_height = 0;
    std::int32_t total = 0;
};

// The cascade `index`'s shape for a `width` by `height` picture, or none when
// its atlas would not fit a GPU texture.
std::optional<RcCascade> rc_cascade(std::int32_t width, std::int32_t height, std::int32_t index) {
    if (width <= 0 || height <= 0 || index < 0 || index >= RADIANCE_CASCADES) {
        return std::nullopt;
    }

    std::int64_t start = 0;
    std::int64_t length = RC_INTERVAL;
    for (std::int32_t step = 0; step < index; ++step) {
        start += length;
        length *= 4;
    }

    const std::int64_t spacing = static_cast<std::int64_t>(RC_PROBE_SPACING) << index;
    const std::int64_t rays = static_cast<std::int64_t>(RC_RAYS) << (index * 2);
    const std::int64_t probes_x = (static_cast<std::int64_t>(width) + spacing - 1) / spacing;
    const std::int64_t probes_y = (static_cast<std::int64_t>(height) + spacing - 1) / spacing;
    const std::int64_t total = probes_x * probes_y * rays;
    if (total <= 0 || total > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }

    constexpr std::int64_t ATLAS_WIDTH = RC_ATLAS_WIDTH;
    const std::int64_t atlas_height = (total + ATLAS_WIDTH - 1) / ATLAS_WIDTH;
    if (atlas_height > RC_MOST_TEXTURE_SIDE) {
        return std::nullopt;
    }

    return RcCascade{.spacing = static_cast<std::int32_t>(spacing),
                     .start = static_cast<std::int32_t>(start),
                     .end = static_cast<std::int32_t>(start + length),
                     .rays = static_cast<std::int32_t>(rays),
                     .probes_x = static_cast<std::int32_t>(probes_x),
                     .probes_y = static_cast<std::int32_t>(probes_y),
                     .atlas_width = static_cast<std::int32_t>(ATLAS_WIDTH),
                     .atlas_height = static_cast<std::int32_t>(atlas_height),
                     .total = static_cast<std::int32_t>(total)};
}

struct LightBuffer {
    std::size_t count = 0;
    std::uint32_t records_offset = 0;  // bytes
    // Whether any recorded light emits, and the bounds of the pixels those
    // lights can reach (inclusive centres +/- their radius).
    bool emits = false;
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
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
    LightBuffer result;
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
        const bool emits = radius > 0 && strength > 0 &&
                           (light.colour.red != 0 || light.colour.green != 0 || light.colour.blue != 0) &&
                           x + radius > 0 && x - radius < width && y + radius > 0 && y - radius < height;
        if (emits) {
            if (!result.emits) {
                result.left = x - radius;
                result.top = y - radius;
                result.right = x + radius;
                result.bottom = y + radius;
            } else {
                result.left = std::min(result.left, x - radius);
                result.top = std::min(result.top, y - radius);
                result.right = std::max(result.right, x + radius);
                result.bottom = std::max(result.bottom, y + radius);
            }

            result.emits = true;
        }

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
    result.count = count;
    result.records_offset = static_cast<std::uint32_t>(records_word_offset * 4);
    return result;
}

// Whether `sky` holds a usable map terrain mask.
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
std::expected<void, std::string> ensure_r8_texture(SDL_GPUDevice* device,
                                                   decltype(&SDL_CreateGPUTexture) create_texture, GPUTexture& texture,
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
    texture.reset(create_texture(device, &info));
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

// Packs the terrain mask and the 4x4/16x16 terrain occupancy hierarchies for
// the changed rectangle into one aligned transfer buffer and one copy pass.
std::expected<void, std::string> upload_terrain_and_hierarchy(
    SDL_GPUDevice* device, SDL_GPUCommandBuffer* commands, const SkyTerrain& sky, std::int32_t dirty_left,
    std::int32_t dirty_top, std::int32_t dirty_right, std::int32_t dirty_bottom, bool shape_changed,
    decltype(&SDL_CreateGPUTexture) create_texture, GPUTexture& terrain_texture, std::int32_t& terrain_width,
    std::int32_t& terrain_height, GPUTexture& fine_texture, std::int32_t& fine_across, std::int32_t& fine_down,
    GPUTexture& coarse_texture, std::int32_t& coarse_across, std::int32_t& coarse_down, GPUTransferBuffer& transfer,
    std::uint32_t& transfer_size, std::uint64_t& uploaded_terrain_bytes, std::uint64_t& uploaded_hierarchy_bytes,
    std::uint64_t& copy_passes, std::uint64_t& upload_regions, std::uint32_t& last_row_pitch, bool& shadow_invalid) {
    shadow_invalid = false;
    const bool terrain_recreated =
        terrain_texture == nullptr || terrain_width != sky.width || terrain_height != sky.height;
    if (auto ensured = ensure_r8_texture(device, create_texture, terrain_texture, terrain_width, terrain_height,
                                         sky.width, sky.height);
        !ensured) {
        return ensured;
    }

    if (terrain_recreated) {
        // The old contents are gone until this frame is submitted.
        shadow_invalid = true;
    }

    PackedUpload pack;
    if (dirty_right > dirty_left && dirty_bottom > dirty_top) {
        const bool full = dirty_left == 0 && dirty_top == 0 && dirty_right == sky.width && dirty_bottom == sky.height;
        if (full) {
            // A cycling upload leaves the texture undefined until submission.
            shadow_invalid = true;
        }

        const std::int32_t rect_width = dirty_right - dirty_left;
        const std::int32_t rect_height = dirty_bottom - dirty_top;
        pack_upload_region(
            pack, terrain_texture.get(), dirty_left, dirty_top, rect_width, rect_height, full,
            [&](std::int32_t row, std::uint8_t* destination, std::size_t row_width) {
                std::memcpy(destination,
                            sky.pixels.data() +
                                (static_cast<std::size_t>(dirty_top + row) * static_cast<std::size_t>(sky.stride)) +
                                static_cast<std::size_t>(dirty_left),
                            row_width);
            });
        last_row_pitch = pack.regions.back().row_pitch;
        uploaded_terrain_bytes += static_cast<std::uint64_t>(rect_width) * static_cast<std::uint64_t>(rect_height);
    }

    const auto pack_hierarchy_level = [&](std::int32_t side, GPUTexture& texture, std::int32_t& stored_across,
                                          std::int32_t& stored_down) -> std::expected<void, std::string> {
        const std::int32_t texture_across = (sky.width + side - 1) / side;
        const std::int32_t texture_down = (sky.height + side - 1) / side;
        const bool recreated = texture == nullptr || stored_across != texture_across || stored_down != texture_down;
        const bool rebuild = shape_changed || recreated;
        if (auto ensured = ensure_r8_texture(device, create_texture, texture, stored_across, stored_down,
                                             texture_across, texture_down);
            !ensured) {
            return ensured;
        }

        if (recreated) {
            shadow_invalid = true;
        }

        std::int32_t left_tile = 0;
        std::int32_t top_tile = 0;
        std::int32_t right_tile = texture_across;
        std::int32_t bottom_tile = texture_down;
        if (!rebuild) {
            left_tile = std::clamp(dirty_left / side, 0, texture_across);
            top_tile = std::clamp(dirty_top / side, 0, texture_down);
            right_tile = std::clamp((dirty_right + side - 1) / side, 0, texture_across);
            bottom_tile = std::clamp((dirty_bottom + side - 1) / side, 0, texture_down);
            if (right_tile <= left_tile || bottom_tile <= top_tile) {
                return {};
            }
        }

        const std::vector<std::uint8_t> states =
            tile_states_rect(sky, side, left_tile, top_tile, right_tile, bottom_tile);
        uploaded_hierarchy_bytes += states.size();
        const std::int32_t rect_across = right_tile - left_tile;
        const std::int32_t rect_down = bottom_tile - top_tile;
        const bool full = left_tile == 0 && top_tile == 0 && rect_across == texture_across && rect_down == texture_down;
        if (full) {
            shadow_invalid = true;
        }

        pack_upload_region(
            pack, texture.get(), left_tile, top_tile, rect_across, rect_down, full,
            [&](std::int32_t row, std::uint8_t* destination, std::size_t row_width) {
                std::memcpy(destination,
                            states.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(rect_across),
                            row_width);
            });
        return {};
    };

    if (auto packed = pack_hierarchy_level(4, fine_texture, fine_across, fine_down); !packed) {
        return packed;
    }

    if (auto packed = pack_hierarchy_level(16, coarse_texture, coarse_across, coarse_down); !packed) {
        return packed;
    }

    if (!pack.regions.empty()) {
        if (auto uploaded = commit_packed_upload(device, commands, pack, transfer, transfer_size); !uploaded) {
            return uploaded;
        }

        ++copy_passes;
        upload_regions += pack.regions.size();
    }

    return {};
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
                                          std::int32_t rows, const Bloom& bloom, bool radiometric) {
    return {.image = {width, height, 0, 0},
            .grid = {columns, rows, bloom.cell, 0},
            .setting = {bloom.threshold, radiometric ? 1u : 0u, 0, 0}};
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

// A texture `width` by `height` pixels of `format` and `usage`.
std::expected<GPUTexture, std::string> make_texture(SDL_GPUDevice* device, decltype(&SDL_CreateGPUTexture) create,
                                                    SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                                                    std::int32_t width, std::int32_t height) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = usage;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    GPUTexture made(create(device, &info), {.device = device});
    if (!made) {
        return std::unexpected(last_error());
    }

    return made;
}

// A radiance cascades target `width` by `height` pixels.
std::expected<GPUTexture, std::string> make_rc_texture(SDL_GPUDevice* device, decltype(&SDL_CreateGPUTexture) create,
                                                       std::int32_t width, std::int32_t height) {
    return make_texture(device, create, RC_FORMAT, RC_USAGE, width, height);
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

std::expected<void, std::string> Presenter::ensure_rc() const {
    if (rc_resolve_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, RC_FORMAT, SDL_GPU_TEXTURETYPE_2D, RC_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' image");
    }

    GPUPipeline emission = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_EMISSION_PS, RC_FORMAT);
    if (!emission) {
        return std::unexpected(last_error());
    }

    GPUPipeline sky = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_SKY_PS, RC_SKY_FORMAT);
    if (!sky) {
        return std::unexpected(last_error());
    }

    const auto supports_mask = [&](SDL_GPUTextureFormat format) {
        return SDL_GPUTextureSupportsFormat(device_, format, SDL_GPU_TEXTURETYPE_2D, GAME_IMAGE_USAGE);
    };
    mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    if (mask_format_override_) {
        if (supports_mask(*mask_format_override_)) {
            mask_format_ = *mask_format_override_;
        }
    } else if (supports_mask(SDL_GPU_TEXTUREFORMAT_R16_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R16_UINT;
    } else if (supports_mask(SDL_GPU_TEXTUREFORMAT_R32_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R32_UINT;
    } else if (supports_mask(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT)) {
        mask_format_ = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
    }

    if (mask_format_ == SDL_GPU_TEXTUREFORMAT_INVALID) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' occupancy pyramid");
    }

    GPUPipeline occupancy = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_OCCUPANCY_PS, mask_format_);
    if (!occupancy) {
        return std::unexpected(last_error());
    }

    const auto supports_sdf = [&](SDL_GPUTextureFormat format) {
        return SDL_GPUTextureSupportsFormat(device_, format, SDL_GPU_TEXTURETYPE_2D, GAME_IMAGE_USAGE);
    };
    sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    if (sdf_format_override_) {
        if (supports_sdf(*sdf_format_override_)) {
            sdf_format_ = *sdf_format_override_;
        }
    } else if (supports_sdf(SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT)) {
        sdf_format_ = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
    } else if (supports_sdf(RC_FORMAT)) {
        sdf_format_ = RC_FORMAT;
    }

    if (sdf_format_ == SDL_GPU_TEXTUREFORMAT_INVALID) {
        return std::unexpected("the GPU cannot draw and read the radiance cascades' distance field");
    }

    GPUPipeline flood = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_FLOOD_PS, sdf_format_);
    if (!flood) {
        return std::unexpected(last_error());
    }

    GPUPipeline rays = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_RAYS_PS, RC_FORMAT);
    if (!rays) {
        return std::unexpected(last_error());
    }

    GPUPipeline merge = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_MERGE_PS, RC_FORMAT);
    if (!merge) {
        return std::unexpected(last_error());
    }

    GPUPipeline gather = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_GATHER_PS, RC_FORMAT);
    if (!gather) {
        return std::unexpected(last_error());
    }

    GPUPipeline resolve = make_pipeline(device_, shaders::QUAD_VS, shaders::RC_RESOLVE_PS, GAME_IMAGE_FORMAT);
    if (!resolve) {
        return std::unexpected(last_error());
    }

    rc_emission_ = std::move(emission);
    rc_sky_ = std::move(sky);
    rc_flood_ = std::move(flood);
    rc_occupancy_ = std::move(occupancy);
    rc_rays_ = std::move(rays);
    rc_merge_ = std::move(merge);
    rc_gather_ = std::move(gather);
    rc_resolve_ = std::move(resolve);
    return {};
}

std::expected<void, std::string> Presenter::fit_image(std::int32_t width, std::int32_t height, bool bloom) const {
    const bool fits = image_ && image_width_ == width && image_height_ == height;
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = GAME_IMAGE_FORMAT;
    info.usage = GAME_IMAGE_USAGE;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    if (!fits) {
        GPUTexture made(create_texture_(device_, &info), {.device = device_});
        if (!made) {
            return std::unexpected(last_error());
        }

        image_ = std::move(made);
        image_width_ = width;
        image_height_ = height;
        bloomed_.reset();
    }

    if (bloom && !bloomed_) {
        GPUTexture made(create_texture_(device_, &info), {.device = device_});
        if (!made) {
            return std::unexpected(last_error());
        }

        bloomed_ = std::move(made);
    }
    return {};
}

std::expected<void, std::string> Presenter::fit_rc(std::int32_t width, std::int32_t height) const {
    const bool fits = rc_width_ == width && rc_height_ == height && rc_emission_texture_ && rc_sdf_a_ && rc_sdf_b_ &&
                      rc_probe_ && rc_ping_a_ && rc_ping_b_ && rc_raw_scratch_ && rc_mask_.at(0) && rc_mask_.at(1) &&
                      rc_mask_.at(2) && lit_image_;
    if (fits) {
        return {};
    }

    std::array<RcCascade, RADIANCE_CASCADES> cascades{};
    for (std::int32_t index = 0; index < RADIANCE_CASCADES; ++index) {
        const std::optional<RcCascade> found = rc_cascade(width, height, index);
        if (!found) {
            return std::unexpected("the radiance cascades don't fit this picture");
        }

        cascades.at(static_cast<std::size_t>(index)) = *found;
    }

    auto emission = make_rc_texture(device_, create_texture_, width, height);
    if (!emission) {
        return std::unexpected(emission.error());
    }

    auto sdf_a = make_texture(device_, create_texture_, sdf_format_, GAME_IMAGE_USAGE, width, height);
    if (!sdf_a) {
        return std::unexpected(sdf_a.error());
    }

    auto sdf_b = make_texture(device_, create_texture_, sdf_format_, GAME_IMAGE_USAGE, width, height);
    if (!sdf_b) {
        return std::unexpected(sdf_b.error());
    }

    const RcCascade& first = cascades.at(0);
    auto probe = make_rc_texture(device_, create_texture_, first.probes_x, first.probes_y);
    if (!probe) {
        return std::unexpected(probe.error());
    }

    std::int32_t atlas_height = 0;
    for (const RcCascade& cascade : cascades) {
        atlas_height = std::max(atlas_height, cascade.atlas_height);
    }

    auto ping_a = make_rc_texture(device_, create_texture_, RC_ATLAS_WIDTH, atlas_height);
    if (!ping_a) {
        return std::unexpected(ping_a.error());
    }

    auto ping_b = make_rc_texture(device_, create_texture_, RC_ATLAS_WIDTH, atlas_height);
    if (!ping_b) {
        return std::unexpected(ping_b.error());
    }

    auto raw_scratch = make_rc_texture(device_, create_texture_, RC_ATLAS_WIDTH, atlas_height);
    if (!raw_scratch) {
        return std::unexpected(raw_scratch.error());
    }

    std::array<GPUTexture, 3> masks;
    std::int32_t mask_width = width;
    std::int32_t mask_height = height;
    for (GPUTexture& mask : masks) {
        mask_width = (mask_width + 3) / 4;
        mask_height = (mask_height + 3) / 4;
        auto made = make_texture(device_, create_texture_, mask_format_, GAME_IMAGE_USAGE, mask_width, mask_height);
        if (!made) {
            return std::unexpected(made.error());
        }

        mask = std::move(*made);
    }

    auto lit = make_texture(device_, create_texture_, GAME_IMAGE_FORMAT, GAME_IMAGE_USAGE, width, height);
    if (!lit) {
        return std::unexpected(lit.error());
    }

    rc_emission_texture_ = std::move(*emission);
    rc_sdf_a_ = std::move(*sdf_a);
    rc_sdf_b_ = std::move(*sdf_b);
    rc_probe_ = std::move(*probe);
    rc_ping_a_ = std::move(*ping_a);
    rc_ping_b_ = std::move(*ping_b);
    rc_raw_scratch_ = std::move(*raw_scratch);
    rc_mask_ = std::move(masks);
    lit_image_ = std::move(*lit);
    rc_width_ = width;
    rc_height_ = height;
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
    GPUTexture made_grid(create_texture_(device_, &info), {.device = device_});
    if (!made_grid) {
        return std::unexpected(last_error());
    }

    GPUTexture made_other(create_texture_(device_, &info), {.device = device_});
    if (!made_other) {
        return std::unexpected(last_error());
    }

    grid_ = std::move(made_grid);
    grid_other_ = std::move(made_other);
    grid_width_ = columns;
    grid_height_ = rows;
    return {};
}

std::expected<void, std::string> Presenter::draw(const wh::sdl::CommandBuffer& commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const GPURenderer& renderer,
                                                 const renderer::Palette& palette, const FrameEffects& effects) const {
    return draw_colour(commands.get(), commands, screen, place, renderer, palette, effects);
}

std::expected<void, std::string> Presenter::draw_colour(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::CommandBuffer& submitted,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette,
                                                        const FrameEffects& effects) const {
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
    const auto reset_rc = [&] {
        rc_emission_.reset();
        rc_sky_.reset();
        rc_flood_.reset();
        rc_occupancy_.reset();
        rc_rays_.reset();
        rc_merge_.reset();
        rc_gather_.reset();
        rc_resolve_.reset();
        rc_emission_texture_.reset();
        rc_sdf_a_.reset();
        rc_sdf_b_.reset();
        rc_probe_.reset();
        lit_image_.reset();
        rc_ping_a_.reset();
        rc_ping_b_.reset();
        rc_raw_scratch_.reset();
        for (GPUTexture& mask : rc_mask_) {
            mask.reset();
        }

        mask_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
        sdf_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
        rc_width_ = 0;
        rc_height_ = 0;
        terrain_ = std::make_shared<Terrain>(device_);
        sky_cache_ = std::make_shared<SkyCache>(device_);
    };
    const auto fallback = [&](std::string reason) {
        resolve_error_ = std::move(reason);
        image_.reset();
        resolve_.reset();
        present_image_.reset();
        bloom_source_.reset();
        blur_.reset();
        bloom_.reset();
        reset_rc();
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
    // The ordinary game image and bloom grid are allocated before the
    // optional radiance cascades, so a tight allocation budget fails GI and
    // still draws the full-colour picture.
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

    // The radiance cascades run when asked, unless they could not be prepared:
    // the full-colour path still draws the picture with the cascades' ambient
    // lighting instead.
    bool rc_ready = false;
    if (effects.global_illumination && !rc_error_) {
        if (auto ready = ensure_rc(); !ready) {
            rc_error_ = std::move(ready.error());
            reset_rc();
        } else if (auto fitted = fit_rc(width, height); !fitted) {
            rc_error_ = std::move(fitted.error());
            reset_rc();
        } else {
            rc_ready = true;
        }
    }

    // The sky's terrain mask: the frame's map terrain when provided, else
    // the renderer's view casts so fixtures without a map still shade.
    const bool map_terrain = rc_ready && has_sky_terrain(inputs.sky);
    bool terrain_content_changed = false;
    std::uint64_t terrain_content_revision = terrain_->content_revision;
    std::int32_t dirty_left = 0;
    std::int32_t dirty_top = 0;
    std::int32_t dirty_right = 0;
    std::int32_t dirty_bottom = 0;
    if (map_terrain) {
        const SkyTerrain& sky = inputs.sky;
        const bool changed = !terrain_->uploaded || terrain_->texture == nullptr || terrain_->width != sky.width ||
                             terrain_->height != sky.height || terrain_->stride != sky.stride ||
                             terrain_->revision != sky.revision || terrain_->source != sky.pixels.data();
        if (changed) {
            const auto width_size = static_cast<std::size_t>(sky.width);
            const auto height_size = static_cast<std::size_t>(sky.height);
            const bool shape_same =
                terrain_->texture != nullptr && terrain_->width == sky.width && terrain_->height == sky.height &&
                terrain_->fine != nullptr && terrain_->coarse != nullptr && terrain_->pixels_width == sky.width &&
                terrain_->pixels_height == sky.height && terrain_->pixels.size() == width_size * height_size;
            std::uint64_t scanned_bytes = 0;
            std::int32_t left = sky.width;
            std::int32_t top = sky.height;
            std::int32_t right = 0;
            std::int32_t bottom = 0;
            std::vector<std::uint8_t> full_pixels;
            if (!shape_same) {
                left = 0;
                top = 0;
                right = sky.width;
                bottom = sky.height;
                full_pixels.resize(width_size * height_size);
                if (sky.stride == sky.width) {
                    std::memcpy(full_pixels.data(), sky.pixels.data(), full_pixels.size());
                } else {
                    for (std::int32_t row = 0; row < sky.height; ++row) {
                        std::memcpy(
                            full_pixels.data() + (static_cast<std::size_t>(row) * width_size),
                            sky.pixels.data() + (static_cast<std::size_t>(row) * static_cast<std::size_t>(sky.stride)),
                            width_size);
                    }
                }
            } else {
                bool used_hint = false;
                // A hint is only valid for the same pixel buffer: a new map
                // reusing this presenter must scan even when its revision
                // follows the old one by one.
                if (terrain_->source == sky.pixels.data() && sky.revision == terrain_->revision + 1 && sky.dirty) {
                    const std::int32_t hint_left = std::clamp(sky.dirty->left, 0, sky.width);
                    const std::int32_t hint_top = std::clamp(sky.dirty->top, 0, sky.height);
                    const std::int32_t hint_right = std::clamp(sky.dirty->right, 0, sky.width);
                    const std::int32_t hint_bottom = std::clamp(sky.dirty->bottom, 0, sky.height);
                    if (hint_right > hint_left && hint_bottom > hint_top) {
                        left = hint_left;
                        top = hint_top;
                        right = hint_right;
                        bottom = hint_bottom;
                        used_hint = true;
                    }
                }

                if (!used_hint) {
                    for (std::int32_t y = 0; y < sky.height; ++y) {
                        const std::uint8_t* source_row =
                            sky.pixels.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(sky.stride));
                        const std::uint8_t* old_row =
                            terrain_->pixels.data() + (static_cast<std::size_t>(y) * width_size);
                        scanned_bytes += width_size;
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

                        left = std::min(left, first);
                        right = std::max(right, last + 1);
                        top = std::min(top, y);
                        bottom = std::max(bottom, y + 1);
                    }
                }
            }

            const bool has_content = right > left && bottom > top;
            std::vector<std::uint8_t> dirty_pixels;
            if (has_content && shape_same) {
                const std::int32_t rect_width = right - left;
                const std::int32_t rect_height = bottom - top;
                dirty_pixels.resize(static_cast<std::size_t>(rect_width) * static_cast<std::size_t>(rect_height));
                for (std::int32_t row = top; row < bottom; ++row) {
                    std::memcpy(dirty_pixels.data() +
                                    (static_cast<std::size_t>(row - top) * static_cast<std::size_t>(rect_width)),
                                sky.pixels.data() +
                                    (static_cast<std::size_t>(row) * static_cast<std::size_t>(sky.stride)) +
                                    static_cast<std::size_t>(left),
                                static_cast<std::size_t>(rect_width));
                }
            }

            if (!has_content) {
                // A descriptor-only revision: no terrain, hierarchy or sky
                // work is needed, just commit the new metadata.
                terrain_->uploaded = false;
                auto terrain = terrain_;
                const std::uint64_t generation = ++terrain->generation;
                const std::int32_t stride = sky.stride;
                const std::uint64_t revision = sky.revision;
                const std::uint8_t* source = sky.pixels.data();
                submitted.after_submit([terrain, generation, stride, revision, source] {
                    if (terrain->generation != generation) {
                        return;
                    }

                    terrain->stride = stride;
                    terrain->revision = revision;
                    terrain->source = source;
                    terrain->uploaded = true;
                });
            } else {
                terrain_content_changed = true;
                terrain_content_revision = terrain_->content_revision + 1;
                dirty_left = left;
                dirty_top = top;
                dirty_right = right;
                dirty_bottom = bottom;
                std::uint64_t hierarchy_bytes = 0;
                std::uint64_t terrain_bytes = 0;
                std::uint64_t copy_passes = 0;
                std::uint64_t upload_regions = 0;
                std::uint32_t last_row_pitch = 0;
                bool shadow_invalid = false;
                if (auto uploaded = upload_terrain_and_hierarchy(
                        device_, commands, sky, left, top, right, bottom, !shape_same, create_texture_,
                        terrain_->texture, terrain_->width, terrain_->height, terrain_->fine, terrain_->fine_width,
                        terrain_->fine_height, terrain_->coarse, terrain_->coarse_width, terrain_->coarse_height,
                        terrain_->transfer, terrain_->transfer_size, terrain_bytes, hierarchy_bytes, copy_passes,
                        upload_regions, last_row_pitch, shadow_invalid);
                    !uploaded) {
                    rc_error_ = std::move(uploaded.error());
                    reset_rc();
                    rc_ready = false;
                } else {
                    terrain_->uploaded = false;
                    if (shadow_invalid) {
                        terrain_->pixels_width = 0;
                        terrain_->pixels_height = 0;
                    }
                    auto terrain = terrain_;
                    const std::uint64_t generation = ++terrain->generation;
                    const std::int32_t stride = sky.stride;
                    const std::uint64_t revision = sky.revision;
                    const std::uint8_t* source = sky.pixels.data();
                    const std::uint64_t committed_content_revision = terrain_content_revision;
                    const std::int32_t committed_width = sky.width;
                    const std::int32_t committed_height = sky.height;
                    const bool replace_pixels = !shape_same;
                    const std::uint64_t uploaded_pixels = terrain_bytes;
                    const std::uint64_t committed_copy_passes = copy_passes;
                    const std::uint64_t committed_upload_regions = upload_regions;
                    const std::uint32_t committed_row_pitch = last_row_pitch;
                    const std::uint64_t committed_scan_bytes = scanned_bytes;
                    auto full_commit = std::make_shared<std::vector<std::uint8_t>>(std::move(full_pixels));
                    auto dirty_commit = std::make_shared<std::vector<std::uint8_t>>(std::move(dirty_pixels));
                    const std::int32_t rect_left = left;
                    const std::int32_t rect_top = top;
                    const std::int32_t rect_right = right;
                    const std::int32_t rect_bottom = bottom;
                    submitted.after_submit([terrain, generation, stride, revision, source, committed_content_revision,
                                            committed_width, committed_height, uploaded_pixels, hierarchy_bytes,
                                            committed_copy_passes, committed_upload_regions, committed_row_pitch,
                                            committed_scan_bytes, replace_pixels, rect_left, rect_top, rect_right,
                                            rect_bottom, full_commit, dirty_commit] {
                        if (terrain->generation != generation) {
                            return;
                        }

                        terrain->stride = stride;
                        terrain->revision = revision;
                        terrain->source = source;
                        terrain->uploaded = true;
                        terrain->content_revision = committed_content_revision;
                        terrain->uploads += 1;
                        terrain->uploaded_bytes += uploaded_pixels;
                        terrain->hierarchy_bytes += hierarchy_bytes;
                        terrain->copy_passes += committed_copy_passes;
                        terrain->upload_regions += committed_upload_regions;
                        terrain->last_row_pitch = committed_row_pitch;
                        terrain->scan_bytes += committed_scan_bytes;
                        terrain->pixels_width = committed_width;
                        terrain->pixels_height = committed_height;
                        if (replace_pixels) {
                            terrain->pixels = std::move(*full_commit);
                        } else if (rect_right > rect_left && rect_bottom > rect_top) {
                            const std::int32_t rect_width = rect_right - rect_left;
                            for (std::int32_t row = rect_top; row < rect_bottom; ++row) {
                                std::memcpy(terrain->pixels.data() +
                                                (static_cast<std::size_t>(row) *
                                                 static_cast<std::size_t>(terrain->pixels_width)) +
                                                static_cast<std::size_t>(rect_left),
                                            dirty_commit->data() + (static_cast<std::size_t>(row - rect_top) *
                                                                    static_cast<std::size_t>(rect_width)),
                                            static_cast<std::size_t>(rect_width));
                            }
                        }
                    });
                }
            }
        }
    }

    // The sky grid is aligned to map pixels. The whole map's cells are
    // preferred, so its result stays cached across camera movement; a map
    // too large for one texture falls back to the view's interpolated cell
    // range from one before it to two after it (-1/+2). Moving the camera
    // leaves the terrain's cells fixed. The grid texture is allocated before
    // deciding the resolve's lighting so an allocation failure still leaves
    // the full-colour path with the ordinary lighting.
    const std::int32_t cell = RC_SKY_CELL;
    std::int32_t view_left = 0;
    std::int32_t view_top = 0;
    std::int32_t map_width = width;
    std::int32_t map_height = height;
    std::int64_t last_map_column = 0;
    std::int64_t last_map_row = 0;
    std::int32_t anchor_column = 0;
    std::int32_t anchor_row = 0;
    std::int32_t sky_columns = 0;
    std::int32_t sky_rows = 0;
    RcSkyUniforms sky_uniforms{};
    std::array<SDL_GPUTexture*, 3> sky_textures{};
    std::uint64_t current_content_revision = 0;
    const auto floor_divide = [](std::int64_t value, std::int64_t divisor) {
        return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
    };
    if (rc_ready) {
        view_left = map_terrain ? inputs.sky.left : 0;
        view_top = map_terrain ? inputs.sky.top : 0;
        const auto as_int = [](std::int64_t value) {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(value, std::numeric_limits<std::int32_t>::min(),
                                                                      std::numeric_limits<std::int32_t>::max()));
        };
        // The interpolated cell nearest a map pixel at `map_pixel`: the same
        // fixed-point cell coordinate the resolve shader uses.
        const auto cell_coordinate = [&](std::int64_t map_pixel) {
            const std::int64_t fixed =
                floor_divide((map_pixel * 256) - (static_cast<std::int64_t>(cell - 1) * 128), cell);
            return floor_divide(fixed, 256);
        };
        map_width = map_terrain ? terrain_->width : width;
        map_height = map_terrain ? terrain_->height : height;
        last_map_column = std::max(map_width - 1, 0) / cell;
        last_map_row = std::max(map_height - 1, 0) / cell;
        const std::int64_t whole_columns = last_map_column + 1;
        const std::int64_t whole_rows = last_map_row + 1;
        const bool whole_map = whole_columns <= RC_MOST_SKY_SIDE && whole_rows <= RC_MOST_SKY_SIDE;
        std::int64_t first_column = 0;
        std::int64_t last_column = last_map_column;
        std::int64_t first_row = 0;
        std::int64_t last_row = last_map_row;
        if (!whole_map) {
            // Resolve clamps every sampled map cell to the map's own cells, so
            // the grid holds only those clamped cells; a view outside the map
            // keeps sampling the map's edge cells instead of an open out-of-map
            // cell.
            first_column = std::clamp(cell_coordinate(view_left) - 1, std::int64_t{0}, last_map_column);
            last_column = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_left) + width - 1) + 2,
                                     std::int64_t{0}, last_map_column);
            first_row = std::clamp(cell_coordinate(view_top) - 1, std::int64_t{0}, last_map_row);
            last_row = std::clamp(cell_coordinate(static_cast<std::int64_t>(view_top) + height - 1) + 2,
                                  std::int64_t{0}, last_map_row);
        }
        sky_columns = as_int(last_column - first_column + 1);
        sky_rows = as_int(last_row - first_row + 1);
        anchor_column = as_int(first_column);
        anchor_row = as_int(first_row);
        sky_uniforms = RcSkyUniforms{
            .grid = {sky_columns, sky_rows, cell, 0},
            .map = {map_width, map_height, 0, 0},
            .anchor = {anchor_column, anchor_row, 0, 0},
            .tiles = {map_terrain ? terrain_->fine_width : 0, map_terrain ? terrain_->fine_height : 0,
                      map_terrain ? terrain_->coarse_width : 0, map_terrain ? terrain_->coarse_height : 0},
            .flags = {map_terrain ? 1 : 0, 0, 0, 0}};
        SDL_GPUTexture* sky_terrain = map_terrain ? terrain_->texture.get() : renderer.casts();
        sky_textures = {sky_terrain, map_terrain ? terrain_->fine.get() : renderer.casts(),
                        map_terrain ? terrain_->coarse.get() : renderer.casts()};
        current_content_revision = map_terrain ? terrain_content_revision : std::uint64_t{0};
        auto sky_cache = sky_cache_;
        if (sky_cache->texture == nullptr || sky_cache->columns != sky_columns || sky_cache->rows != sky_rows) {
            auto made = make_texture(device_, create_texture_, RC_SKY_FORMAT, RC_SKY_USAGE, sky_columns, sky_rows);
            if (!made) {
                rc_error_ = std::move(made.error());
                reset_rc();
                rc_ready = false;
            } else {
                sky_cache->texture = std::move(*made);
                sky_cache->columns = sky_columns;
                sky_cache->rows = sky_rows;
                sky_cache->valid = false;
            }
        }
    }

    // The cascades read the style's lighting for their ambient light when it
    // is there, or the frame's own global lighting. The full-colour resolve
    // keeps the style's lighting unless the cascades replaced it, or fell
    // back to the cascades' lighting.
    Lighting rc_lighting = effects.global_lighting;
    if (effects.global_illumination && style.lighting) {
        rc_lighting = *style.lighting;
    }

    Lighting resolve_lighting{};
    bool resolve_has_lighting = false;
    if (effects.global_illumination) {
        if (!rc_ready) {
            resolve_lighting = rc_lighting;
            resolve_has_lighting = true;
        }
    } else if (style.lighting) {
        resolve_lighting = *style.lighting;
        resolve_has_lighting = true;
    }

    ResolveUniforms resolving = resolve_uniforms(width, height, palette, style.drop_shadow);
    resolving.image.at(2) = look ? 65535 : 255;
    constexpr std::int32_t WHOLE_FRACTION = 0x10000;
    resolving.fade = {static_cast<std::uint32_t>(std::clamp(inputs.fade.screen_flash, 0, WHOLE_FRACTION)),
                      static_cast<std::uint32_t>(std::clamp(inputs.fade.to_black, 0, WHOLE_FRACTION)), 0, 0};
    std::size_t light_count = 0;
    std::uint32_t light_offset = 0;
    LightBuffer lights;
    if (resolve_has_lighting || rc_ready) {
        if (resolve_has_lighting) {
            light_uniforms(resolving, resolve_lighting, inputs.lights);
        }

        lights = build_light_buffer(inputs.lights, width, height, light_upload_);
        light_count = lights.count;
        light_offset = lights.records_offset;
        if (resolve_has_lighting) {
            resolving.light_limits.at(1) = static_cast<std::uint32_t>(lights.count);
            resolving.light_limits.at(3) = lights.records_offset;
        }

        if (auto uploaded = upload_words(device_, commands, light_upload_, light_words_, light_words_size_,
                                         light_transfer_, light_transfer_size_, create_effect_buffer_);
            !uploaded) {
            return fallback(std::move(uploaded.error()));
        }
    }

    std::array<std::int32_t, 4> particle_setting{};
    if (style.particles && !inputs.particles.empty()) {
        constexpr std::uint32_t WHOLE = 256;
        const ParticleBuffer particles = build_particle_buffer(inputs.particles, width, height, particle_upload_);
        if (particles.count != 0) {
            if (auto uploaded = upload_words(device_, commands, particle_upload_, particle_words_, particle_words_size_,
                                             particle_transfer_, particle_transfer_size_, create_effect_buffer_);
                !uploaded) {
                return fallback(std::move(uploaded.error()));
            }

            particle_setting = {static_cast<std::int32_t>(particles.count),
                                static_cast<std::int32_t>(std::min(style.particles->strength, WHOLE)),
                                static_cast<std::int32_t>(particles.records_offset), 0};
            if (!rc_ready) {
                resolving.particle_count = particle_setting;
            }
        }
    }

    // A whole-target pass whose quad draws over every pixel it replaces.
    const auto draw_full = [&](SDL_GPUTexture* texture, const GPUPipeline& pipeline,
                               std::span<SDL_GPUTexture*> textures, std::int32_t target_width,
                               std::int32_t target_height, const auto& uniforms, std::span<SDL_GPUBuffer*> buffers = {},
                               bool cycle = true, const SDL_Rect* scissor = nullptr, bool load = false,
                               const SDL_GPUViewport* viewport = nullptr) -> std::expected<void, std::string> {
        SDL_GPUColorTargetInfo target{};
        target.texture = texture;
        target.load_op = load ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_DONT_CARE;
        target.store_op = SDL_GPU_STOREOP_STORE;
        target.cycle = cycle;
        const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
        if (!pass) {
            return std::unexpected(last_error());
        }

        const QuadUniforms quad{.area = {0, 0, target_width, target_height},
                                .target = {target_width, target_height, 0, 0}};
        SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
        if (!textures.empty()) {
            SDL_BindGPUFragmentStorageTextures(pass.get(), 0, textures.data(),
                                               static_cast<std::uint32_t>(textures.size()));
        }

        if (!buffers.empty()) {
            SDL_BindGPUFragmentStorageBuffers(pass.get(), 0, buffers.data(),
                                              static_cast<std::uint32_t>(buffers.size()));
        }
        if (scissor != nullptr) {
            SDL_SetGPUScissor(pass.get(), scissor);
        }
        if (viewport != nullptr) {
            SDL_SetGPUViewport(pass.get(), viewport);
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

    SDL_GPUTexture* lit_picture = image_.get();
    if (rc_ready) {
        std::array<RcCascade, RADIANCE_CASCADES> cascades{};
        for (std::int32_t index = 0; index < RADIANCE_CASCADES; ++index) {
            const std::optional<RcCascade> found = rc_cascade(width, height, index);
            if (!found) {
                return fallback("the radiance cascades don't fit this picture");
            }

            cascades.at(static_cast<std::size_t>(index)) = *found;
        }

        SDL_GPUTexture* sdf_from = rc_sdf_a_.get();
        if (lights.emits) {
            const RcEmissionUniforms emission{
                .image = {width, height, 0, 0},
                .light_limits = {0u, static_cast<std::uint32_t>(light_count), 0u, light_offset}};
            std::array<SDL_GPUBuffer*, 1> emission_buffers{light_count == 0 ? empty_.get() : light_words_.get()};
            const std::int32_t emission_left = std::clamp(lights.left, 0, width);
            const std::int32_t emission_top = std::clamp(lights.top, 0, height);
            const std::int32_t emission_right = static_cast<std::int32_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(lights.right) + 1, 0, width));
            const std::int32_t emission_bottom = static_cast<std::int32_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(lights.bottom) + 1, 0, height));
            if (emission_right > emission_left && emission_bottom > emission_top) {
                const SDL_Rect emission_scissor{.x = emission_left,
                                                .y = emission_top,
                                                .w = emission_right - emission_left,
                                                .h = emission_bottom - emission_top};
                if (auto done = draw_full(rc_emission_texture_.get(), rc_emission_, std::span<SDL_GPUTexture*>{}, width,
                                          height, emission, emission_buffers, true, &emission_scissor);
                    !done) {
                    return done;
                }
            }

            // The occupancy pyramid: 4x4 pixel bitmasks, then 16x16 and 64x64
            // masks of non-empty children, built from the frame's caster mask.
            SDL_GPUTexture* mask_source = renderer.casts();
            std::int32_t mask_source_width = width;
            std::int32_t mask_source_height = height;
            for (std::size_t level = 0; level < rc_mask_.size(); ++level) {
                const std::int32_t mask_width = (mask_source_width + 3) / 4;
                const std::int32_t mask_height = (mask_source_height + 3) / 4;
                const RcOccupancyUniforms occupancy{.source = {mask_source_width, mask_source_height, 0, 0}};
                std::array<SDL_GPUTexture*, 1> occupancy_textures{mask_source};
                if (auto done = draw_full(rc_mask_.at(level).get(), rc_occupancy_, occupancy_textures, mask_width,
                                          mask_height, occupancy);
                    !done) {
                    return done;
                }

                mask_source = rc_mask_.at(level).get();
                mask_source_width = mask_width;
                mask_source_height = mask_height;
            }

            std::int32_t jump = 1;
            const std::int32_t limit = std::max(width, height);
            while (jump <= limit / 2) {
                jump *= 2;
            }

            // The first flood seeds from the caster mask; later passes refine
            // the nearest offset. Each ping-pong target recycles at most once
            // per frame; later writes into it reuse its backing.
            {
                std::array<SDL_GPUTexture*, 2> flood_textures{rc_sdf_b_.get(), renderer.casts()};
                if (auto done =
                        draw_full(rc_sdf_a_.get(), rc_flood_, flood_textures, width, height,
                                  RcFloodUniforms{.image = {width, height, 0, 0}, .jump = {jump, 1, 0, 0}}, {}, true);
                    !done) {
                    return done;
                }
            }

            sdf_from = rc_sdf_a_.get();
            bool sdf_a_written = true;
            bool sdf_b_written = false;
            SDL_GPUTexture* sdf_to = rc_sdf_b_.get();
            for (jump /= 2; jump >= 1; jump /= 2) {
                const bool fresh = sdf_to == rc_sdf_b_.get() ? !sdf_b_written : !sdf_a_written;
                std::array<SDL_GPUTexture*, 2> flood_textures{sdf_from, renderer.casts()};
                if (auto done =
                        draw_full(sdf_to, rc_flood_, flood_textures, width, height,
                                  RcFloodUniforms{.image = {width, height, 0, 0}, .jump = {jump, 0, 0, 0}}, {}, fresh);
                    !done) {
                    return done;
                }

                if (sdf_to == rc_sdf_b_.get()) {
                    sdf_b_written = true;
                } else {
                    sdf_a_written = true;
                }

                std::swap(sdf_from, sdf_to);
            }
        }

        auto sky_cache = sky_cache_;
        const bool sky_grid_matches =
            map_terrain && sky_cache->valid && sky_cache->texture != nullptr && sky_cache->columns == sky_columns &&
            sky_cache->rows == sky_rows && sky_cache->map_width == map_width && sky_cache->map_height == map_height &&
            sky_cache->anchor_column == anchor_column && sky_cache->anchor_row == anchor_row &&
            sky_cache->grid_columns == sky_columns && sky_cache->grid_rows == sky_rows && sky_cache->cell == cell;
        const bool sky_hit = sky_grid_matches && sky_cache->content_revision == current_content_revision;
        if (!sky_hit) {
            bool scheduled = false;
            bool pass_ran = false;
            std::uint64_t pass_cells = 0;
            if (map_terrain && sky_cache->texture != nullptr && sky_cache->columns == sky_columns &&
                sky_cache->rows == sky_rows) {
                // An edited terrain changes only the sky cells whose rays can
                // reach the dirty pixels: starting columns within 256 pixels
                // horizontally and starting rows between the dirty rows and 256
                // pixels below them.
                const std::int64_t reach = 256 + (2 * static_cast<std::int64_t>(cell));
                const std::int64_t affected_left = std::max<int64_t>(0, floor_divide(dirty_left - reach, cell));
                const std::int64_t affected_right =
                    std::min<int64_t>(last_map_column, floor_divide(dirty_right + reach, cell));
                const std::int64_t affected_top =
                    std::max<int64_t>(0, floor_divide(dirty_top - (2 * static_cast<std::int64_t>(cell)), cell));
                const std::int64_t affected_bottom =
                    std::min<int64_t>(last_map_row, floor_divide(dirty_bottom + reach, cell));
                const std::int64_t cached_last_column = anchor_column + sky_columns - 1;
                const std::int64_t cached_last_row = anchor_row + sky_rows - 1;
                const std::int64_t update_left = std::max(affected_left, static_cast<std::int64_t>(anchor_column));
                const std::int64_t update_top = std::max(affected_top, static_cast<std::int64_t>(anchor_row));
                const std::int64_t update_right = std::min(affected_right, cached_last_column);
                const std::int64_t update_bottom = std::min(affected_bottom, cached_last_row);
                if (terrain_content_changed && sky_grid_matches && update_right >= update_left &&
                    update_bottom >= update_top) {
                    const auto local_left = static_cast<std::int32_t>(update_left - anchor_column);
                    const auto local_top = static_cast<std::int32_t>(update_top - anchor_row);
                    const auto local_width = static_cast<std::int32_t>(update_right - update_left + 1);
                    const auto local_height = static_cast<std::int32_t>(update_bottom - update_top + 1);
                    const SDL_GPUViewport viewport{.x = static_cast<float>(local_left),
                                                   .y = static_cast<float>(local_top),
                                                   .w = static_cast<float>(local_width),
                                                   .h = static_cast<float>(local_height),
                                                   .min_depth = 0.0f,
                                                   .max_depth = 1.0f};
                    if (auto done = draw_full(sky_cache->texture.get(), rc_sky_, sky_textures, local_width,
                                              local_height, sky_uniforms, {}, false, nullptr, true, &viewport);
                        !done) {
                        return done;
                    }

                    pass_ran = true;
                    pass_cells = static_cast<std::uint64_t>(local_width) * static_cast<std::uint64_t>(local_height);
                    scheduled = true;
                } else if (terrain_content_changed && sky_grid_matches) {
                    // The edit cannot affect any cell in the cached viewport
                    // grid; only the content revision advances.
                    scheduled = true;
                }
            }

            if (!scheduled) {
                // Cycling the sky grid invalidates its old contents until this
                // frame is submitted.
                sky_cache->valid = false;
                if (auto done =
                        draw_full(sky_cache->texture.get(), rc_sky_, sky_textures, sky_columns, sky_rows, sky_uniforms);
                    !done) {
                    return done;
                }

                pass_ran = true;
                pass_cells = static_cast<std::uint64_t>(sky_columns) * static_cast<std::uint64_t>(sky_rows);
            }

            if (map_terrain) {
                const std::uint64_t generation = ++sky_cache->generation;
                submitted.after_submit([sky_cache, generation, map_width, map_height, current_content_revision,
                                        anchor_column, anchor_row, sky_columns, sky_rows, pass_ran, pass_cells] {
                    if (sky_cache->generation != generation) {
                        return;
                    }

                    sky_cache->valid = true;
                    sky_cache->map_width = map_width;
                    sky_cache->map_height = map_height;
                    sky_cache->content_revision = current_content_revision;
                    sky_cache->anchor_column = anchor_column;
                    sky_cache->anchor_row = anchor_row;
                    sky_cache->grid_columns = sky_columns;
                    sky_cache->grid_rows = sky_rows;
                    sky_cache->cell = cell;
                    if (pass_ran) {
                        ++sky_cache->builds;
                        sky_cache->cells_updated += pass_cells;
                    }
                });
            } else {
                sky_cache->valid = false;
            }
        }

        const RcCascade& first = cascades.at(0);
        if (lights.emits) {
            SDL_GPUTexture* raw_scratch = rc_raw_scratch_.get();
            SDL_GPUTexture* upper_atlas = rc_ping_a_.get();
            for (std::int32_t index = RADIANCE_CASCADES - 1; index >= 0; --index) {
                const auto lower_index = static_cast<std::size_t>(index);
                const RcCascade& cascade = cascades.at(lower_index);
                const std::array<std::int32_t, 4> clip{lights.left, lights.top, lights.right, lights.bottom};
                const RcRaysUniforms rays{
                    .image = {width, height, 0, 0},
                    .cascade = {cascade.spacing, cascade.start, cascade.end, 0},
                    .grid = {cascade.probes_x, cascade.probes_y, cascade.rays, cascade.atlas_width},
                    .layout = {cascade.total, index == RADIANCE_CASCADES - 1 ? 1 : 0, 0, 0},
                    .clip = clip};
                std::array<SDL_GPUTexture*, 5> ray_textures{rc_emission_texture_.get(), sdf_from, rc_mask_.at(0).get(),
                                                            rc_mask_.at(1).get(), rc_mask_.at(2).get()};
                SDL_GPUTexture* ray_target = index == RADIANCE_CASCADES - 1 ? upper_atlas : raw_scratch;
                if (auto done =
                        draw_full(ray_target, rc_rays_, ray_textures, cascade.atlas_width, cascade.atlas_height, rays);
                    !done) {
                    return done;
                }

                if (index == RADIANCE_CASCADES - 1) {
                    continue;
                }

                const RcCascade& upper = cascades.at(lower_index + 1);
                const RcMergeUniforms merge{
                    .image = {width, height, 0, 0},
                    .lower = {cascade.probes_x, cascade.probes_y, cascade.rays, cascade.atlas_width},
                    .upper = {upper.probes_x, upper.probes_y, upper.rays, upper.atlas_width},
                    .spacing = {cascade.spacing, upper.spacing, cascade.total, upper.total}};
                std::array<SDL_GPUTexture*, 2> merge_textures{raw_scratch, upper_atlas};
                SDL_GPUTexture* merge_target = upper_atlas == rc_ping_a_.get() ? rc_ping_b_.get() : rc_ping_a_.get();
                if (auto done = draw_full(merge_target, rc_merge_, merge_textures, cascade.atlas_width,
                                          cascade.atlas_height, merge);
                    !done) {
                    return done;
                }

                upper_atlas = merge_target;
            }

            const RcGatherUniforms gather{.grid = {first.probes_x, first.probes_y, first.rays, first.atlas_width},
                                          .layout = {first.total, 0, 0, 0}};
            std::array<SDL_GPUTexture*, 1> gather_textures{upper_atlas};
            if (auto done =
                    draw_full(rc_probe_.get(), rc_gather_, gather_textures, first.probes_x, first.probes_y, gather);
                !done) {
                return done;
            }
        }

        std::array<std::uint32_t, 4> rc_rig = lighting_rig(rc_lighting);
        rc_rig.at(3) = std::max(rc_rig.at(3), RC_BACK_SHARE);
        const RcResolveUniforms resolve_rc{.image = {width, height, look ? 65535 : 255, 0},
                                           .probes = {first.spacing, first.probes_x, first.probes_y, 0},
                                           .light_rig = rc_rig,
                                           .light_limits = {RC_MOST_LIGHT, lights.emits ? 1u : 0u, 0u, 0u},
                                           .particle_count = particle_setting,
                                           .fade = resolving.fade,
                                           .sky_grid = {sky_columns, sky_rows, cell, 0},
                                           .sky_anchor = {view_left, view_top, anchor_column, anchor_row},
                                           .sky_map = {map_width, map_height, 0, 0}};
        std::array<SDL_GPUTexture*, 4> resolve_textures{image_.get(), renderer.layers(), rc_probe_.get(),
                                                        sky_cache->texture.get()};
        std::array<SDL_GPUBuffer*, 1> resolve_buffers{particle_setting.at(0) == 0 ? empty_.get()
                                                                                  : particle_words_.get()};
        if (auto done =
                draw_full(lit_image_.get(), rc_resolve_, resolve_textures, width, height, resolve_rc, resolve_buffers);
            !done) {
            return done;
        }

        lit_picture = lit_image_.get();
    }

    if (look) {
        std::array<SDL_GPUTexture*, 2> source_textures{lit_picture, renderer.layers()};
        if (auto done = draw_full(grid_.get(), bloom_source_, source_textures, columns, rows,
                                  bloom_source_uniforms(width, height, columns, rows, *look, rc_ready));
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

        std::array<SDL_GPUTexture*, 3> add_textures{lit_picture, renderer.layers(), grid_.get()};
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
        SDL_GPUTexture* picture = look ? bloomed_.get() : lit_picture;
        SDL_BindGPUGraphicsPipeline(pass.get(), present_image_.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, &picture, 1);
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    }

    return {};
}

std::expected<void, std::string> Presenter::draw(const wh::sdl::CommandBuffer& commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const CPUPicture& picture,
                                                 const renderer::Palette& palette) const {
    // Without a shadow the shader reads no layer and no cast, but each of
    // its textures needs one bound.
    SDL_GPUTexture* indices = picture.indices();
    return draw_planes(commands.get(), screen, place,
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
