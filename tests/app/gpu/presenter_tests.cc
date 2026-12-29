// SPDX-License-Identifier: GPL-3.0-or-later
// The presenter shows the renderer's target resolved with its effects, or
// a CPU picture directly through the palette. Read back the placed rectangle
// and the rest of the screen on every available GPU driver. Without a GPU
// the tests skip.
#include <colour/colour_picture.hh>
#include <colour/radiance_cascades.hh>
#include <colour/sky_grid.hh>
#include <colour/terrain_mask.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct wh::gpu::testing::PresenterAccess {
    // The state left by a device that refused the full-colour pass.
    static void refuse_resolve(Presenter& presenter) { presenter.colour_->error_ = "unsupported game image"; }

    static void refuse_effect_buffers(Presenter& presenter) {
        presenter.colour_->make_buffer_ = [](SDL_GPUDevice*, const SDL_GPUBufferCreateInfo*) -> SDL_GPUBuffer* {
            SDL_SetError("effect buffer allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        };
    }

    static void allow_effect_buffers(Presenter& presenter) { presenter.colour_->make_buffer_ = SDL_CreateGPUBuffer; }

    static SDL_GPUTexture* refuse_rc_texture(SDL_GPUDevice* device, const SDL_GPUTextureCreateInfo* info) {
        if (info->format == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT) {
            SDL_SetError("radiance cascade allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        }

        return SDL_CreateGPUTexture(device, info);
    }

    static SDL_GPUTexture* refuse_picture_texture(SDL_GPUDevice* device, const SDL_GPUTextureCreateInfo* info) {
        if (info->format == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT) {
            if (ordinary_pictures > 0) {
                --ordinary_pictures;
                return SDL_CreateGPUTexture(device, info);
            }

            SDL_SetError("radiance cascade allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        }

        return SDL_CreateGPUTexture(device, info);
    }

    static void refuse_global_illumination_textures(Presenter& presenter) {
        presenter.colour_->make_texture_ = &PresenterAccess::refuse_rc_texture;
    }

    static void refuse_picture_after(Presenter& presenter, int allowed) {
        ordinary_pictures = allowed;
        presenter.colour_->make_texture_ = &PresenterAccess::refuse_picture_texture;
    }

    static SDL_GPUTexture* limited_texture(SDL_GPUDevice* device, const SDL_GPUTextureCreateInfo* info) {
        const std::size_t bytes =
            static_cast<std::size_t>(info->width) * static_cast<std::size_t>(info->height) *
            (info->format == SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT ? std::size_t{16} : std::size_t{8});
        if (texture_used + bytes > texture_budget) {
            SDL_SetError("texture budget exceeded");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        }

        texture_used += bytes;
        return SDL_CreateGPUTexture(device, info);
    }

    static void constrain_textures(Presenter& presenter, std::size_t budget) {
        texture_budget = budget;
        texture_used = 0;
        presenter.colour_->make_texture_ = &PresenterAccess::limited_texture;
    }

    static void allow_textures(Presenter& presenter) { presenter.colour_->make_texture_ = SDL_CreateGPUTexture; }

    static SDL_GPUTexture* refuse_terrain_texture(SDL_GPUDevice* device, const SDL_GPUTextureCreateInfo* info) {
        if (info->format == SDL_GPU_TEXTUREFORMAT_R8_UINT) {
            SDL_SetError("radiance cascade allocation failed");  // NOLINT(cppcoreguidelines-pro-type-vararg): SDL error
            return nullptr;
        }

        return SDL_CreateGPUTexture(device, info);
    }

    static void refuse_terrain_textures(Presenter& presenter) {
        presenter.colour_->make_texture_ = &PresenterAccess::refuse_terrain_texture;
    }

    // On a scene without map terrain, the sky visibility grid is the only
    // R8_UINT texture drawn through the presenter's texture factory.
    static void refuse_sky_textures(Presenter& presenter) { refuse_terrain_textures(presenter); }

    // The two ping-pong atlases after a draw: `index` 0 is the final merged
    // cascade 0, and 1 is the merged cascade 1 left in the other tile.
    static SDL_GPUTexture* raw_cascade(const Presenter& presenter, std::size_t index) {
        if (index == 0) {
            return presenter.colour_->cascades_.ping_a_.get();
        }

        if (index == 1) {
            return presenter.colour_->cascades_.ping_b_.get();
        }

        return nullptr;
    }

    static SDL_GPUTexture* merged_cascade(const Presenter& presenter, std::size_t index) {
        return raw_cascade(presenter, index);
    }

    static std::uint64_t sky_builds(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.cache_->builds;
    }

    static std::uint64_t sky_cells_updated(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.cache_->cells_updated;
    }

    static std::uint64_t terrain_uploads(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->uploads;
    }

    static std::uint64_t terrain_uploaded_bytes(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->uploaded_bytes;
    }

    static std::uint64_t terrain_hierarchy_bytes(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->hierarchy_bytes;
    }

    static std::uint64_t terrain_copy_passes(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->copy_passes;
    }

    static std::uint64_t terrain_upload_regions(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->upload_regions;
    }

    static std::uint32_t terrain_last_row_pitch(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->last_row_pitch;
    }

    static std::uint64_t terrain_scan_bytes(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.terrain_.state_->scan_bytes;
    }

    static SDL_GPUTextureFormat sdf_format(const Presenter& presenter) {
        return presenter.colour_->cascades_.sdf_format_;
    }

    static void force_sdf_format(Presenter& presenter, SDL_GPUTextureFormat format) {
        presenter.colour_->cascades_.sdf_format_override_ = format;
    }

    static SDL_GPUTexture* sky_texture(const Presenter& presenter) {
        return presenter.colour_->cascades_.sky_.cache_->texture.get();
    }

    static SDL_GPUTexture* mask_texture(const Presenter& presenter, std::size_t level) {
        return level < presenter.colour_->cascades_.mask_.size() ? presenter.colour_->cascades_.mask_.at(level).get()
                                                                 : nullptr;
    }

    static SDL_GPUTextureFormat mask_format(const Presenter& presenter) {
        return presenter.colour_->cascades_.mask_format_;
    }

    static void force_mask_format(Presenter& presenter, SDL_GPUTextureFormat format) {
        presenter.colour_->cascades_.mask_format_override_ = format;
    }

    static inline std::size_t texture_budget = std::numeric_limits<std::size_t>::max();
    static inline std::size_t texture_used = 0;
    static inline int ordinary_pictures = 0;
};

using wh::gpu::CPUPicture;
using wh::gpu::FrameEffects;
using wh::gpu::GPURenderer;
using wh::gpu::Presenter;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::renderer::ClipRect;
using wh::renderer::FadeState;
using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::gpu::Blend;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::casts_shadow;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::EffectInputs;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::Light;
using wh::renderer::gpu::Lighting;
using wh::renderer::gpu::MOST_PARTICLES;
using wh::renderer::gpu::Particle;
using wh::renderer::gpu::Particles;
using wh::renderer::gpu::Pixel;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::shadow_falls_on;
using wh::renderer::gpu::SkyDirtyRect;
using wh::renderer::gpu::Style;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::SwapchainTexture;

namespace {

constexpr std::int32_t IMAGE_WIDTH = 7;
constexpr std::int32_t IMAGE_HEIGHT = 5;
constexpr std::int32_t SCREEN_WIDTH = 23;
constexpr std::int32_t SCREEN_HEIGHT = 17;
constexpr std::int32_t CHANNELS = 4;
constexpr std::uint8_t SOLID = 255;
// The image's first index; each pixel has its own.
constexpr std::int32_t FIRST_INDEX = 10;
// What the screen holds before: red, green, blue and alpha no palette
// colour has.
constexpr std::array<std::uint8_t, CHANNELS> BEFORE{1, 2, 3, 4};
constexpr float UNIT = 255.0F;
// A colour's 256ths.
constexpr std::uint32_t WHOLE_COLOUR = 256;

Palette make_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {.red = static_cast<std::uint8_t>(index),
                          .green = static_cast<std::uint8_t>(SOLID - index),
                          .blue = static_cast<std::uint8_t>(index * 7)};
    }

    return palette;
}

std::int32_t index_at(std::int32_t x, std::int32_t y) { return FIRST_INDEX + (y * IMAGE_WIDTH) + x; }

// The renderer's target with each pixel its own index.
GPURenderer drawn_image(const GPU& gpu) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    Pixels run;
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            run.pixels.push_back({.x = x, .y = y, .colour = static_cast<std::uint8_t>(index_at(x, y))});
        }
    }

    FrameOps frame;
    frame.ops.emplace_back(std::move(run));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame));
    must(commands.submit());
    return renderer;
}

// The same image drawn by the CPU, on a surface whose rows are longer than
// the image, and uploaded.
CPUPicture uploaded_image(const GPU& gpu) {
    constexpr std::int32_t STRIDE = IMAGE_WIDTH + 3;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(STRIDE) * IMAGE_HEIGHT, 0);
    IndexedSurface surface(IMAGE_WIDTH, IMAGE_HEIGHT, STRIDE, bytes);
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            surface.put_pixel(x, y, index_at(x, y));
        }
    }

    CPUPicture picture = must(CPUPicture::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(picture.upload(commands.get(), surface));
    must(commands.submit());
    return picture;
}

// The layer each pixel of the shadowed image is drawn by: the land and a
// thing cast, the water and what is in front cover the background, the
// rest is background.
Layer layer_at(std::int32_t x, std::int32_t y) {
    struct Placed {
        std::int32_t x = 0;
        std::int32_t y = 0;
        Layer layer = Layer::BACK;
    };

    // (1, 1) shades the water behind the land at (3, 3), (2, 1) and (4, 0)
    // shade the background, (5, 2) casts past the image, and the front pixel
    // and the HUD cast nothing.
    constexpr std::array<Placed, 7> PLACED{{{.x = 1, .y = 1, .layer = Layer::LAND},
                                            {.x = 2, .y = 1, .layer = Layer::LAND},
                                            {.x = 4, .y = 0, .layer = Layer::OBJECT},
                                            {.x = 5, .y = 2, .layer = Layer::LAND},
                                            {.x = 3, .y = 3, .layer = Layer::WATER_SHADOW},
                                            {.x = 0, .y = 0, .layer = Layer::FRONT},
                                            {.x = 6, .y = 0, .layer = Layer::HUD}}};
    for (const Placed& placed : PLACED) {
        if (placed.x == x && placed.y == y) {
            return placed.layer;
        }
    }

    return Layer::BACK;
}

// The renderer's target with each pixel its own index, drawn by the layers
// layer_at says: the background first, then each other pixel again by its
// own layer.
GPURenderer drawn_shadowed_image(const GPU& gpu) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    FrameOps frame;
    std::vector<LayerMark> marks;
    Pixels background;
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            const Pixel pixel{.x = x, .y = y, .colour = static_cast<std::uint8_t>(index_at(x, y))};
            background.pixels.push_back(pixel);
            if (layer_at(x, y) != Layer::BACK) {
                marks.push_back({.first_op = frame.ops.size() + 1, .layer = layer_at(x, y)});
                frame.ops.emplace_back(Pixels{.pixels = {pixel}});
            }
        }
    }

    frame.ops.insert(frame.ops.begin(), std::move(background));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, marks));
    must(commands.submit());
    return renderer;
}

// Whether the shadow falls on the image's pixel (x, y).
bool shaded(std::int32_t x, std::int32_t y, const DropShadow& shadow) {
    const std::int64_t from_x = static_cast<std::int64_t>(x) - shadow.right;
    const std::int64_t from_y = static_cast<std::int64_t>(y) - shadow.down;
    return shadow_falls_on(layer_at(x, y)) && from_x >= 0 && from_x < IMAGE_WIDTH && from_y >= 0 &&
           from_y < IMAGE_HEIGHT &&
           casts_shadow(layer_at(static_cast<std::int32_t>(from_x), static_cast<std::int32_t>(from_y)));
}

// A screen of `format` holding BEFORE.
GPUTexture make_screen(const GPU& gpu, SDL_GPUTextureFormat format) {
    GPUTexture screen = target_texture(gpu, format, SCREEN_WIDTH, SCREEN_HEIGHT);

    const auto channel = [](std::uint8_t value) { return static_cast<float>(value) / UNIT; };
    const SDL_FColor before{
        .r = channel(BEFORE[0]), .g = channel(BEFORE[1]), .b = channel(BEFORE[2]), .a = channel(BEFORE[3])};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, {.texture = screen.get(), .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT},
                                   before));
    must(commands.submit());
    return screen;
}

SwapchainTexture as_screen(const GPUTexture& texture) {
    return {.texture = texture.get(), .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT};
}

// What the screen should hold, red, green, blue and alpha a pixel. With a
// `clear` index, what it held before under that index, and its alpha before
// under the others. With a `shadow`, the shadowed image's pixels it falls on
// keep its part of their colour.
std::vector<std::array<std::uint8_t, CHANNELS>> expected_screen(const ClipRect& place, const Palette& palette,
                                                                std::optional<std::int32_t> clear = std::nullopt,
                                                                std::optional<DropShadow> shadow = std::nullopt) {
    std::vector<std::array<std::uint8_t, CHANNELS>> pixels;
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            if (x < place.left || x >= place.right || y < place.top || y >= place.bottom) {
                pixels.push_back(BEFORE);
                continue;
            }

            const std::int32_t image_x = ((x - place.left) * IMAGE_WIDTH) / (place.right - place.left);
            const std::int32_t image_y = ((y - place.top) * IMAGE_HEIGHT) / (place.bottom - place.top);
            const std::int32_t index = index_at(image_x, image_y);
            if (index == clear) {
                pixels.push_back(BEFORE);
                continue;
            }

            const auto& colour = palette.at(static_cast<std::size_t>(index));
            const std::uint32_t kept =
                shadow && shaded(image_x, image_y, *shadow) ? std::min(shadow->kept, WHOLE_COLOUR) : WHOLE_COLOUR;
            const auto part = [&](std::uint8_t channel) {
                return static_cast<std::uint8_t>((channel * kept) / WHOLE_COLOUR);
            };
            pixels.push_back({part(colour.red), part(colour.green), part(colour.blue), clear ? BEFORE[3] : SOLID});
        }
    }

    return pixels;
}

// What the screen should hold for the integer game image `image` shown over
// `place`, red, green, blue and alpha a pixel. The world picture is opaque;
// outside the place the screen keeps BEFORE.
std::vector<std::array<std::uint8_t, CHANNELS>> expected_resolved_screen(const RgbaImage& image,
                                                                         const ClipRect& place) {
    std::vector<std::array<std::uint8_t, CHANNELS>> pixels;
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            if (x < place.left || x >= place.right || y < place.top || y >= place.bottom) {
                pixels.push_back(BEFORE);
                continue;
            }

            const std::int32_t image_x = ((x - place.left) * image.width) / (place.right - place.left);
            const std::int32_t image_y = ((y - place.top) * image.height) / (place.bottom - place.top);
            const std::size_t at = (static_cast<std::size_t>((image_y * image.width) + image_x) * CHANNELS);
            pixels.push_back({image.pixels.at(at), image.pixels.at(at + 1), image.pixels.at(at + 2), SOLID});
        }
    }

    return pixels;
}

// The first pixel the screen shows otherwise than expected, or "". A BGRA
// screen holds blue first.
std::string first_difference(const std::vector<std::uint8_t>& shown,
                             const std::vector<std::array<std::uint8_t, CHANNELS>>& expected,
                             SDL_GPUTextureFormat format) {
    const bool blue_first = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    for (std::size_t pixel = 0; pixel < expected.size(); ++pixel) {
        const std::size_t at = pixel * CHANNELS;
        const std::array<std::uint8_t, CHANNELS> rgba{shown.at(at + (blue_first ? 2 : 0)), shown.at(at + 1),
                                                      shown.at(at + (blue_first ? 0 : 2)), shown.at(at + 3)};
        if (rgba != expected[pixel]) {
            const std::size_t width = SCREEN_WIDTH;
            return std::format("pixel ({}, {}): shown {}, expected {}", pixel % width, pixel / width, rgba,
                               expected[pixel]);
        }
    }

    return {};
}

// The swapchain's usual formats.
constexpr std::array<SDL_GPUTextureFormat, 2> FORMATS{SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                                                      SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};

// Twice the image's size, and a size no whole number scales to.
constexpr std::array<ClipRect, 2> PLACES{ClipRect{.left = 3, .top = 2, .right = 17, .bottom = 12},
                                         ClipRect{.left = 1, .top = 1, .right = 11, .bottom = 8}};

// What a fresh screen of `format` shows once `draw` has drawn on it.
template <typename Draw>
std::vector<std::uint8_t> presented(const GPU& gpu, SDL_GPUTextureFormat format, const Draw& draw) {
    const GPUTexture screen = make_screen(gpu, format);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(draw(commands, as_screen(screen)));
    must(commands.submit());
    return read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
}

// The radiance cascades' tests draw a whole screen with two palette colours:
// white for the sky and a grey for what casts.
constexpr SDL_GPUTextureFormat RC_SCREEN_FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr ClipRect WHOLE_SCREEN{.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT};

// A fresh `width` by `height` screen of `format` holding BEFORE, and what it
// shows once `draw` has drawn on it.
GPUTexture make_screen_of(const GPU& gpu, SDL_GPUTextureFormat format, std::int32_t width, std::int32_t height) {
    GPUTexture screen = target_texture(gpu, format, width, height);
    const auto channel = [](std::uint8_t value) { return static_cast<float>(value) / UNIT; };
    const SDL_FColor before{
        .r = channel(BEFORE[0]), .g = channel(BEFORE[1]), .b = channel(BEFORE[2]), .a = channel(BEFORE[3])};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands,
                                   {.texture = screen.get(),
                                    .width = static_cast<std::uint32_t>(width),
                                    .height = static_cast<std::uint32_t>(height)},
                                   before));
    must(commands.submit());
    return screen;
}

template <typename Draw>
std::vector<std::uint8_t> presented_of(const GPU& gpu, SDL_GPUTextureFormat format, std::int32_t width,
                                       std::int32_t height, const Draw& draw) {
    const GPUTexture screen = make_screen_of(gpu, format, width, height);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(draw(commands, SwapchainTexture{.texture = screen.get(),
                                         .width = static_cast<std::uint32_t>(width),
                                         .height = static_cast<std::uint32_t>(height)}));
    must(commands.submit());
    return read_back(gpu, screen.get(), width, height, CHANNELS);
}

std::array<std::uint8_t, 3> colour_in(const std::vector<std::uint8_t>& shown, std::int32_t width, std::int32_t x,
                                      std::int32_t y) {
    const auto at = static_cast<std::size_t>((y * width) + x) * CHANNELS;
    return {shown.at(at), shown.at(at + 1), shown.at(at + 2)};
}

Palette rc_palette() {
    Palette palette{};
    palette.at(1) = {.red = 255, .green = 255, .blue = 255};
    palette.at(2) = {.red = 64, .green = 64, .blue = 64};
    return palette;
}

// A screen of white sky, with `wall` drawn by the land layer and so casting.
GPURenderer rc_scene(const GPU& gpu, std::int32_t width, std::int32_t height,
                     std::optional<ClipRect> wall = std::nullopt) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, width, height));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 0, .right = width, .bottom = height}, .colour = 1});
    std::vector<LayerMark> marks;
    if (wall) {
        marks.push_back({.first_op = 1, .layer = Layer::LAND});
        frame.ops.emplace_back(Fill{.area = *wall, .colour = 2});
    }

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, marks));
    must(commands.submit());
    return renderer;
}

// A screen of white sky with each of `walls` drawn by the land layer and so
// casting.
GPURenderer rc_blocks_scene(const GPU& gpu, std::int32_t width, std::int32_t height,
                            std::initializer_list<ClipRect> walls) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, width, height));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 0, .right = width, .bottom = height}, .colour = 1});
    std::vector<LayerMark> marks;
    for (const ClipRect& wall : walls) {
        marks.push_back({.first_op = frame.ops.size(), .layer = Layer::LAND});
        frame.ops.emplace_back(Fill{.area = wall, .colour = 2});
    }

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, marks));
    must(commands.submit());
    return renderer;
}

// The rendered target's pixels and layers for the CPU `resolved()` reference.
void rc_target(const GPURenderer& renderer, IndexedSurface& target, LayerPlanes& planes,
               std::optional<ClipRect> wall = std::nullopt) {
    const std::int32_t width = renderer.width();
    const std::int32_t height = renderer.height();
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            const bool blocked = wall && x >= wall->left && x < wall->right && y >= wall->top && y < wall->bottom;
            target.put_pixel(x, y, blocked ? 2 : 1);
            planes.wrote(x, y, blocked ? Layer::LAND : Layer::BACK);
        }
    }
}

// A map's terrain mask for the sky's light: one byte a map pixel, nonzero
// where terrain casts sky shadows. `revision` changes when the terrain does.
struct SkyMap {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> terrain{};
    std::uint64_t revision = 1;

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) {
            return 0;
        }

        return terrain.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                          static_cast<std::size_t>(x));
    }
};

SkyMap rc_sky_map(std::int32_t width, std::int32_t height) {
    return {.width = width,
            .height = height,
            .terrain = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0),
            .revision = 1};
}

void rc_map_fill(SkyMap& map, const ClipRect& area, std::uint8_t value) {
    for (std::int32_t y = std::max(area.top, 0); y < std::min(area.bottom, map.height); ++y) {
        for (std::int32_t x = std::max(area.left, 0); x < std::min(area.right, map.width); ++x) {
            map.terrain.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(map.width)) +
                           static_cast<std::size_t>(x)) = value;
        }
    }

    ++map.revision;
}

// A view of `map` from `(view_left, view_top)` on `width` by `height` pixels:
// white background, the map's terrain drawn by the land layer, and `objects`
// drawn by the object layer.
GPURenderer rc_map_scene(const GPU& gpu, const SkyMap& map, std::int32_t view_left, std::int32_t view_top,
                         std::int32_t width, std::int32_t height, std::initializer_list<ClipRect> objects = {}) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, width, height));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 0, .right = width, .bottom = height}, .colour = 1});
    std::vector<LayerMark> marks;
    std::vector<Pixel> land;
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            if (map.at(view_left + x, view_top + y) != 0) {
                land.push_back({.x = x, .y = y, .colour = 2});
            }
        }
    }

    if (!land.empty()) {
        marks.push_back({.first_op = frame.ops.size(), .layer = Layer::LAND});
        frame.ops.emplace_back(Pixels{.pixels = std::move(land)});
    }

    for (const ClipRect& object : objects) {
        marks.push_back({.first_op = frame.ops.size(), .layer = Layer::OBJECT});
        frame.ops.emplace_back(Fill{.area = object, .colour = 2});
    }

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, marks));
    must(commands.submit());
    return renderer;
}

EffectInputs rc_sky_inputs(const SkyMap& map, std::int32_t view_left, std::int32_t view_top) {
    EffectInputs inputs;
    inputs.sky = {.pixels = map.terrain,
                  .width = map.width,
                  .height = map.height,
                  .stride = map.width,
                  .revision = map.revision,
                  .left = view_left,
                  .top = view_top};
    return inputs;
}

std::vector<std::uint8_t> rc_draw_view(const GPU& gpu, Presenter& presenter, const GPURenderer& renderer,
                                       const Palette& palette, const FrameEffects& effects) {
    const std::int32_t width = renderer.width();
    const std::int32_t height = renderer.height();
    return presented_of(
        gpu, RC_SCREEN_FORMAT, width, height, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = width, .bottom = height}, renderer,
                                  palette, effects);
        });
}

wh::gpu::FrameEffects rc_effects(const EffectInputs& inputs, const Lighting& lighting,
                                 std::optional<wh::renderer::gpu::Bloom> bloom = std::nullopt) {
    return {
        .style = Style{.bloom = bloom}, .inputs = &inputs, .global_illumination = true, .global_lighting = lighting};
}

std::array<std::uint8_t, 3> screen_channel(const std::vector<std::uint8_t>& shown, std::int32_t x, std::int32_t y) {
    const auto at = static_cast<std::size_t>((y * SCREEN_WIDTH) + x) * CHANNELS;
    return {shown.at(at), shown.at(at + 1), shown.at(at + 2)};
}

}  // namespace

// Each test makes one device a driver and goes through its cases on it: a
// device a case is slow to make.

TEST_CASE("the presenter shows the target through the palette over its place", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        Presenter presenter = must(Presenter::create(gpu.device, format));
        // The places of PLACES, the whole screen, and past the screen's top
        // left.
        for (const ClipRect& place :
             {PLACES[0], PLACES[1], ClipRect{.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT},
              ClipRect{.left = -3, .top = -2, .right = 9, .bottom = 6}}) {
            INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                           << place.right << ", " << place.bottom);
            const std::vector<std::uint8_t> shown =
                presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                    return presenter.draw(commands, screen, place, renderer, palette);
                });
            CHECK(first_difference(shown, expected_screen(place, palette), format) == "");
        }
    }
}

TEST_CASE("a presenter with a clear index leaves the screen as it was under that index", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // The image's first pixel, and one inside it.
        for (const std::int32_t clear : {index_at(0, 0), index_at(3, 2)}) {
            Presenter presenter = must(Presenter::create(gpu.device, format, static_cast<std::uint8_t>(clear)));
            for (const ClipRect& place : PLACES) {
                INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                               << place.right << ", " << place.bottom << ", clear " << clear);
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, place, renderer, palette);
                    });
                CHECK(first_difference(shown, expected_screen(place, palette, clear), format) == "");
            }
        }
    }
}

TEST_CASE("the presenter shows a CPU picture as it shows the renderer's target", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const CPUPicture picture = uploaded_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // Without a clear index, and with one inside the image.
        for (const std::optional<std::int32_t> clear : {std::optional<std::int32_t>{}, std::optional(index_at(3, 2))}) {
            const std::optional<std::uint8_t> clear_index =
                clear ? std::optional<std::uint8_t>(static_cast<std::uint8_t>(*clear)) : std::nullopt;
            const Presenter presenter = must(Presenter::create(gpu.device, format, clear_index));
            for (const ClipRect& place : PLACES) {
                INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                               << place.right << ", " << place.bottom << ", clear " << clear.value_or(-1));
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, place, picture, palette);
                    });
                CHECK(first_difference(shown, expected_screen(place, palette, clear), format) == "");
            }
        }
    }
}

TEST_CASE("a place without pixels or a screen without a texture shows nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    constexpr ClipRect EMPTY{.left = 5, .top = 5, .right = 5, .bottom = 9};
    constexpr ClipRect SOME{.left = 2, .top = 2, .right = 9, .bottom = 7};

    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_image(gpu);
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    const GPUTexture screen = make_screen(gpu, FORMAT);
    const Palette palette = make_palette();

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(commands, as_screen(screen), EMPTY, renderer, palette));
    must(presenter.draw(commands, {}, SOME, renderer, palette));
    must(commands.submit());

    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
    CHECK(first_difference(shown, expected_screen({}, palette), FORMAT) == "");
}

TEST_CASE("a screen format that shows other colours than the palette's makes no presenter", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // sRGB, HDR10 and HDR swapchains', and a compressed one no GPU draws
    // into. (SDL's debug build asserts on SDL_GPU_TEXTUREFORMAT_INVALID
    // instead of refusing it.)
    const SDL_GPUTextureFormat format =
        GENERATE(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM,
                 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM);
    const GPU gpu = make_gpu();
    CHECK_FALSE(Presenter::create(gpu.device, format).has_value());
}

TEST_CASE("with the drop shadow, the background the land and the things cast on keeps part of its colour", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    // The usual shadow, others, one that keeps more than the whole colour,
    // and offsets at the ends of the 32-bit range that point past the image.
    constexpr std::array<DropShadow, 6> SHADOWS{
        DropShadow{},
        DropShadow{.right = 1, .down = 0, .kept = 200},
        DropShadow{.right = -1, .down = 1, .kept = 64},
        DropShadow{.right = 2, .down = 2, .kept = 300},
        DropShadow{.right = std::numeric_limits<std::int32_t>::min(), .down = 0},
        DropShadow{.right = 0, .down = std::numeric_limits<std::int32_t>::max()}};

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // No clear index, and that of a shaded pixel: the screen shows
        // through it as it was, unshaded.
        for (const std::optional<std::int32_t> clear : {std::optional<std::int32_t>{}, std::optional(index_at(4, 3))}) {
            Presenter presenter = must(Presenter::create(
                gpu.device, format, clear ? std::optional(static_cast<std::uint8_t>(*clear)) : std::nullopt));
            for (const DropShadow& shadow : SHADOWS) {
                INFO("format " << static_cast<int>(format) << ", shadow " << shadow.right << ", " << shadow.down << ", "
                               << shadow.kept << ", clear " << clear.value_or(-1));
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, PLACE, renderer, palette,
                                              wh::gpu::FrameEffects{.style = Style{.drop_shadow = shadow}});
                    });
                CHECK(first_difference(shown, expected_screen(PLACE, palette, clear, shadow), format) == "");
            }
        }
    }
}

TEST_CASE("without the drop shadow, the land and the things shade nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    const GPUTexture screen = make_screen(gpu, FORMAT);
    const Palette palette = make_palette();

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(commands, as_screen(screen), PLACE, renderer, palette));
    must(commands.submit());

    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
    CHECK(first_difference(shown, expected_screen(PLACE, palette), FORMAT) == "");
}

TEST_CASE("a failed resolve keeps presenting through the palette with or without a shadow", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    const Palette palette = make_palette();
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    CHECK_FALSE(presenter.fallback_reason());
    wh::gpu::testing::PresenterAccess::refuse_resolve(presenter);

    for (const auto& shadow : {std::optional<DropShadow>{}, std::optional(DropShadow{})}) {
        const auto shown = presented(gpu, FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, PLACE, renderer, palette,
                                  wh::gpu::FrameEffects{.style = Style{.drop_shadow = shadow}});
        });
        CHECK(first_difference(shown, expected_screen(PLACE, palette, std::nullopt, shadow), FORMAT) == "");
        CHECK(presenter.fallback_reason() == "unsupported game image");
    }
}

TEST_CASE("a failed effect buffer allocation keeps the palette and shadow on this and later frames", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    const Palette palette = make_palette();
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    EffectInputs inputs{.lights = {Light{.x = 2, .y = 2, .radius = 5}}};
    const Style style{.drop_shadow = DropShadow{}, .lighting = Lighting{}, .particles = Particles{}};
    const auto show = [&] {
        return presented(gpu, FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, PLACE, renderer, palette, {.style = style, .inputs = &inputs});
        });
    };

    const bool fail_particles = GENERATE(false, true);
    CAPTURE(fail_particles);
    if (fail_particles) {
        // Reuse the light buffer so only the particles need a new allocation.
        static_cast<void>(show());
        REQUIRE_FALSE(presenter.fallback_reason());
    }

    inputs.particles.push_back(Particle{.x = 40, .y = 40});
    wh::gpu::testing::PresenterAccess::refuse_effect_buffers(presenter);
    const auto expected = expected_screen(PLACE, palette, std::nullopt, style.drop_shadow);
    const auto current = show();
    CHECK(first_difference(current, expected, FORMAT) == "");
    CHECK(presenter.fallback_reason() == "effect buffer allocation failed");
    wh::gpu::testing::PresenterAccess::allow_effect_buffers(presenter);
    const auto next = show();
    CHECK(first_difference(next, expected, FORMAT) == "");
}

TEST_CASE("the presenter's full-colour resolve matches resolved() over every format and placement", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SIDE = 5;
    constexpr DropShadow SHADOW{};
    constexpr std::array<ClipRect, 4> PLACES_TO_TEST{
        ClipRect{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE},
        ClipRect{.left = 2, .top = 1, .right = 20, .bottom = 14},
        ClipRect{.left = -2, .top = -1, .right = 9, .bottom = 7},
        ClipRect{.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT},
    };
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = make_palette();
    const GPURenderer renderer = [&] {
        GPURenderer made = must(GPURenderer::create(gpu.device, SIDE, SIDE));
        FrameOps frame;
        Fill fill;
        fill.area = ClipRect{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE};
        fill.colour = 1;
        frame.ops.emplace_back(fill);
        Pixels readable;
        readable.pixels.push_back({.x = 1, .y = 1, .colour = 2});
        frame.ops.emplace_back(std::move(readable));
        Pixels wet;
        wet.pixels.push_back({.x = 3, .y = 3, .colour = 1});
        frame.ops.emplace_back(std::move(wet));
        const std::array<LayerMark, 2> marks{
            {{.first_op = 1, .layer = Layer::READABLE}, {.first_op = 2, .layer = Layer::WATER_SHADOW}}};
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(made.draw(commands.get(), frame, marks));
        must(commands.submit());
        return made;
    }();

    IndexedSurface target(SIDE, SIDE);
    LayerPlanes planes(SIDE, SIDE);
    for (std::int32_t y = 0; y < SIDE; ++y) {
        for (std::int32_t x = 0; x < SIDE; ++x) {
            target.put_pixel(x, y, 1);
            planes.wrote(x, y, Layer::BACK);
        }
    }

    target.put_pixel(1, 1, 2);
    planes.wrote(1, 1, Layer::READABLE);
    planes.wrote(3, 3, Layer::WATER_SHADOW);
    const RgbaImage image = resolved(target, planes, palette, Style{.drop_shadow = SHADOW});

    for (const SDL_GPUTextureFormat format : FORMATS) {
        Presenter presenter = must(Presenter::create(gpu.device, format));
        for (const ClipRect& place : PLACES_TO_TEST) {
            INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                           << place.right << ", " << place.bottom);
            const std::vector<std::uint8_t> shown =
                presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                    return presenter.draw(commands, screen, place, renderer, palette,
                                          wh::gpu::FrameEffects{.style = Style{.drop_shadow = SHADOW}});
                });
            CHECK(first_difference(shown, expected_resolved_screen(image, place), format) == "");
        }
    }
}

TEST_CASE("the presenter fits the game image and bloom grid again for a target of another size", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = make_palette();
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));

    // Grow past both tile sizes, then shrink with all three effects still active.
    for (const std::int32_t side : {5, 69, 11}) {
        const std::int32_t shown_side = std::min(side, SCREEN_HEIGHT);
        const ClipRect place{.left = 0, .top = 0, .right = shown_side, .bottom = shown_side};
        const GPURenderer renderer = [&] {
            GPURenderer made = must(GPURenderer::create(gpu.device, side, side));
            FrameOps frame;
            Fill fill;
            fill.area = {.left = 0, .top = 0, .right = side, .bottom = side};
            fill.colour = 1;
            frame.ops.emplace_back(fill);
            Pixels pixel;
            pixel.pixels.push_back({.x = 0, .y = 0, .colour = 2});
            frame.ops.emplace_back(std::move(pixel));
            CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(made.draw(commands.get(), frame));
            must(commands.submit());
            return made;
        }();

        IndexedSurface target(side, side);
        LayerPlanes planes(side, side);
        for (std::int32_t y = 0; y < side; ++y) {
            for (std::int32_t x = 0; x < side; ++x) {
                target.put_pixel(x, y, x == 0 && y == 0 ? 2 : 1);
            }
        }

        const Style style{.lighting = Lighting{},
                          .particles = Particles{},
                          .bloom = Bloom{.threshold = 100, .cell = 2, .radius = 1, .strength = 256}};
        // The last displayed pixel samples (64, 64) in the larger image.
        const std::int32_t last = ((shown_side - 1) * side) / shown_side;
        const EffectInputs inputs{
            .lights = {Light{.x = last, .y = last, .radius = 3, .colour = {.red = 255, .green = 255, .blue = 255}}},
            .particles = {Particle{.x = last * 16 + 8,
                                   .y = last * 16 + 8,
                                   .radius = 2,
                                   .colour = {.red = 255, .green = 0, .blue = 0},
                                   .strength = 128,
                                   .blend = static_cast<Blend>(2)}}};
        const RgbaImage image = resolved(target, planes, palette, style, inputs);
        const std::vector<std::uint8_t> shown =
            presented(gpu, FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, place, renderer, palette,
                                      wh::gpu::FrameEffects{.style = style, .inputs = &inputs});
            });
        INFO("side " << side);
        CHECK(first_difference(shown, expected_resolved_screen(image, place), FORMAT) == "");
    }
}

TEST_CASE(
    "the presenter's lighting, particles and bloom match resolved() byte for byte over scenes, settings and limits",
    "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Larger than one 16-by-16 tile on each axis, so the particle tiles cross
    // their boundaries.
    constexpr std::int32_t WIDTH = 25;
    constexpr std::int32_t HEIGHT = 19;
    constexpr ClipRect PLACE{.left = 2, .top = 1, .right = 21, .bottom = 15};
    constexpr std::array<Style, 10> STYLES{{
        Style{},
        Style{.drop_shadow = DropShadow{}, .lighting = Lighting{}, .particles = Particles{}},
        Style{.lighting = Lighting{}, .particles = std::nullopt},
        Style{.lighting = std::nullopt, .particles = Particles{.strength = 128}},
        Style{.drop_shadow = DropShadow{},
              .lighting = Lighting{.ambient = {150, 200, 250}, .back_share = 40, .most = 600},
              .particles = Particles{.strength = 0}},
        Style{.bloom = Bloom{}},
        Style{.lighting = Lighting{}, .particles = Particles{}, .bloom = Bloom{}},
        Style{.bloom = Bloom{.threshold = 0, .cell = 1, .radius = 0, .strength = 256}},
        Style{.drop_shadow = DropShadow{}, .bloom = Bloom{.threshold = 254, .cell = 16, .radius = 16, .strength = 512}},
        Style{.lighting = Lighting{},
              .particles = Particles{},
              .bloom = Bloom{.threshold = 999, .cell = 0, .radius = -4, .strength = 999}},
    }};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {.red = static_cast<std::uint8_t>((index * 53) % 256),
                          .green = static_cast<std::uint8_t>((index * 97) % 256),
                          .blue = static_cast<std::uint8_t>((index * 29) % 256)};
    }

    palette[0] = {.red = 255, .green = 255, .blue = 255};
    palette[1] = {.red = 220, .green = 180, .blue = 120};
    palette[2] = {.red = 40, .green = 80, .blue = 160};
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));

    for (std::uint32_t seed = 1; seed <= 2; ++seed) {
        IndexedSurface target(WIDTH, HEIGHT);
        LayerPlanes planes(WIDTH, HEIGHT);
        std::array<std::vector<Pixel>, 8> by_layer;
        std::uint32_t state = (seed * 2246822519U) + 7U;
        const auto next = [&state] {
            state = (state * 1664525U) + 1013904223U;
            return state;
        };
        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                const auto layer = x < 8 && y == 0 ? static_cast<Layer>(x) : static_cast<Layer>(next() % 8U);
                const auto colour = static_cast<std::uint8_t>(next() % 3U);
                target.put_pixel(x, y, colour);
                planes.wrote(x, y, layer);
                by_layer.at(std::to_underlying(layer)).push_back({.x = x, .y = y, .colour = colour});
            }
        }

        FrameOps frame;
        std::vector<LayerMark> marks;
        for (std::size_t layer = 0; layer < by_layer.size(); ++layer) {
            if (by_layer.at(layer).empty()) {
                continue;
            }

            marks.push_back({.first_op = frame.ops.size(), .layer = static_cast<Layer>(layer)});
            frame.ops.emplace_back(Pixels{.pixels = std::move(by_layer.at(layer))});
        }

        CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
        must(renderer.draw(scene_commands.get(), frame, marks));
        must(scene_commands.submit());

        std::vector<Light> lights{
            Light{.x = 5, .y = 5, .radius = 8, .colour = {.red = 255, .green = 255, .blue = 255}},
            Light{.x = 2, .y = 4, .radius = 1, .colour = {.red = 255, .green = 0, .blue = 0}, .strength = 128},
            Light{.x = -100, .y = -100, .radius = 0},
            Light{.x = 1 << 30, .y = -(1 << 30), .radius = 5000, .strength = 900},
            Light{.x = 65536, .y = 65536, .radius = 1024},
        };
        while (lights.size() < 36) {
            lights.push_back(Light{.x = static_cast<std::int32_t>(next() % 40) - 12,
                                   .y = static_cast<std::int32_t>(next() % 40) - 12,
                                   .radius = static_cast<std::int32_t>(next() % 24),
                                   .colour = {.red = static_cast<std::uint8_t>(next() % 256),
                                              .green = static_cast<std::uint8_t>(next() % 256),
                                              .blue = static_cast<std::uint8_t>(next() % 256)},
                                   .strength = next() % 400});
        }

        std::vector<Particle> particles{
            Particle{.x = (2 * 16) + 8, .y = (3 * 16) + 8, .radius = 1, .strength = 256, .blend = Blend::MIX},
            Particle{.x = 1 << 30, .y = -(1 << 30), .radius = 50, .strength = 999, .blend = Blend::ADD},
            Particle{.x = -8, .y = 8, .radius = 1, .blend = Blend::MIX},
            Particle{.x = 0, .y = 0, .radius = 0, .strength = 0, .blend = Blend::ADD},
        };
        while (particles.size() < 270) {
            particles.push_back(Particle{.x = static_cast<std::int32_t>(next() % 300) - 64,
                                         .y = static_cast<std::int32_t>(next() % 300) - 64,
                                         .radius = static_cast<std::int32_t>(next() % 14) - 2,
                                         .colour = {.red = static_cast<std::uint8_t>(next() % 256),
                                                    .green = static_cast<std::uint8_t>(next() % 256),
                                                    .blue = static_cast<std::uint8_t>(next() % 256)},
                                         .strength = next() % 330,
                                         .blend = (next() & 1U) == 0 ? Blend::MIX : Blend::ADD});
        }

        const EffectInputs inputs{
            .lights = std::move(lights),
            .particles = std::move(particles),
            .fade = seed == 1 ? FadeState{.to_black = 0x8000} : FadeState{.to_black = 0x2000, .screen_flash = 0x4000}};
        for (const SDL_GPUTextureFormat format : FORMATS) {
            Presenter presenter = must(Presenter::create(gpu.device, format));
            for (std::size_t style_index = 0; style_index < STYLES.size(); ++style_index) {
                const Style& style = STYLES.at(style_index);
                const RgbaImage image = resolved(target, planes, palette, style, inputs);
                INFO("seed " << seed << ", format " << static_cast<int>(format) << ", style " << style_index);
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, PLACE, renderer, palette,
                                              wh::gpu::FrameEffects{.style = style, .inputs = &inputs});
                    });
                CHECK(first_difference(shown, expected_resolved_screen(image, PLACE), format) == "");
            }
        }
    }
}

TEST_CASE("the presenter's tiled lighting crosses light tiles and adds many lights without 32-bit overflow", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 130;
    constexpr std::int32_t HEIGHT = 70;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = make_palette();
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    Fill fill;
    fill.area = PLACE;
    fill.colour = 1;
    frame.ops.emplace_back(fill);
    CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(scene_commands.get(), frame));
    must(scene_commands.submit());

    std::vector<Light> lights(257, Light{.x = 65, .y = 35, .radius = 8});
    lights.push_back(Light{.x = 65, .y = 35, .radius = 8, .colour = {.red = 1, .green = 1, .blue = 1}});
    // Lights touching each side of the 64-pixel light tile boundary.
    lights.push_back(Light{.x = 63, .y = 64, .radius = 20, .colour = {.red = 255, .green = 0, .blue = 0}});
    lights.push_back(Light{.x = 64, .y = 63, .radius = 20, .colour = {.red = 0, .green = 255, .blue = 0}});
    lights.push_back(Light{.x = 0, .y = 0, .radius = 20, .colour = {.red = 0, .green = 0, .blue = 255}});
    const EffectInputs inputs{.lights = std::move(lights)};
    const Style style{.lighting = Lighting{.most = 1024}};
    const wh::gpu::FrameEffects effects{.style = style, .inputs = &inputs};
    IndexedSurface target(WIDTH, HEIGHT);
    LayerPlanes planes(WIDTH, HEIGHT);
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            target.put_pixel(x, y, 1);
            planes.wrote(x, y, Layer::BACK);
        }
    }

    const RgbaImage image = resolved(target, planes, palette, style, inputs);
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, PLACE, renderer, palette,
                        effects));
    must(commands.submit());
    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    CHECK(shown == image.pixels);

    // Lighting on with no lights still takes the ambient light without
    // reading the empty storage buffer.
    const EffectInputs no_lights;
    const Style ambient{.lighting = Lighting{}};
    const RgbaImage amb = resolved(target, planes, palette, ambient, no_lights);
    CommandBuffer ambient_commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(ambient_commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, PLACE, renderer,
                        palette, wh::gpu::FrameEffects{.style = ambient, .inputs = &no_lights}));
    must(ambient_commands.submit());
    CHECK(read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS) == amb.pixels);
}

TEST_CASE("the presenter's bloom takes overbright lights and particles through the full resolve", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 21;
    constexpr std::int32_t HEIGHT = 13;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    Palette palette{};
    palette[1] = {.red = 255, .green = 100, .blue = 0};
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = PLACE, .colour = 0});
    frame.ops.emplace_back(Pixels{.pixels = {{.x = 2, .y = 2, .colour = 1}}});
    CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(scene_commands.get(), frame));
    must(scene_commands.submit());

    IndexedSurface target(WIDTH, HEIGHT);
    target.put_pixel(2, 2, 1);
    const LayerPlanes planes(WIDTH, HEIGHT);
    const Particle ember{.x = (15 * 16) + 8,
                         .y = (7 * 16) + 8,
                         .radius = 3,
                         .colour = {.red = 255, .green = 255, .blue = 255},
                         .strength = 256,
                         .blend = Blend::ADD};
    const EffectInputs inputs{.lights = {Light{.x = 2, .y = 2, .radius = 1}},
                              .particles = std::vector<Particle>(MOST_PARTICLES, ember)};
    const Style plain{.lighting = Lighting{.back_share = 256, .most = 512}, .particles = Particles{}};
    const RgbaImage without_bloom = resolved(target, planes, palette, plain, inputs);
    Style glow = plain;
    glow.bloom = Bloom{.threshold = 200, .cell = 2, .radius = 1, .strength = 256};
    const RgbaImage with_bloom = resolved(target, planes, palette, glow, inputs);
    // Both the light (below the threshold when clipped) and the particles
    // reach a black pixel outside their own footprint.
    constexpr std::size_t NEAR_LIGHT = ((2 * static_cast<std::size_t>(WIDTH)) + 3) * CHANNELS;
    constexpr std::size_t NEAR_PARTICLES = ((7 * static_cast<std::size_t>(WIDTH)) + 18) * CHANNELS;
    CHECK(without_bloom.pixels.at(NEAR_LIGHT) == 0);
    CHECK(with_bloom.pixels.at(NEAR_LIGHT) > 0);
    CHECK(without_bloom.pixels.at(NEAR_PARTICLES) == 0);
    CHECK(with_bloom.pixels.at(NEAR_PARTICLES) > 0);
    Style zero_strength = glow;
    zero_strength.bloom->strength = 0;

    // The last particle mixes a nearly full 16-bit pixel back to black.
    // Radius one leaves no glowing neighbours that could hide a bad mix.
    Particle point = ember;
    point.radius = 1;
    const EffectInputs unmixed{.particles = std::vector<Particle>(MOST_PARTICLES - 1, point)};
    EffectInputs mixed = unmixed;
    mixed.particles.push_back(Particle{.x = point.x,
                                       .y = point.y,
                                       .radius = point.radius,
                                       .colour = {.red = 0, .green = 0, .blue = 0},
                                       .blend = Blend::MIX});
    const RgbaImage dark = resolved(target, planes, palette, glow, mixed);
    constexpr std::size_t PARTICLE_CENTRE = ((7 * static_cast<std::size_t>(WIDTH)) + 15) * CHANNELS;
    CHECK(resolved(target, planes, palette, glow, unmixed).pixels.at(PARTICLE_CENTRE) == 255);
    CHECK(dark.pixels.at(PARTICLE_CENTRE) == 0);

    for (const SDL_GPUTextureFormat format : FORMATS) {
        Presenter presenter = must(Presenter::create(gpu.device, format));
        const auto draw_with = [&](const Style& style, const EffectInputs& input) {
            return presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, PLACE, renderer, palette,
                                      wh::gpu::FrameEffects{.style = style, .inputs = &input});
            });
        };
        for (const Style& style : {glow, plain, zero_strength}) {
            const RgbaImage& expected = style.bloom && style.bloom->strength > 0 ? with_bloom : without_bloom;
            CHECK(first_difference(draw_with(style, inputs), expected_resolved_screen(expected, PLACE), format) == "");
        }
        CHECK(first_difference(draw_with(glow, mixed), expected_resolved_screen(dark, PLACE), format) == "");
    }
}

TEST_CASE("a clear presenter ignores the lighting, particles, bloom and fade inputs", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_image(gpu);
    const Palette palette = make_palette();
    const std::int32_t clear = index_at(3, 2);
    const EffectInputs inputs{
        .lights = {Light{.x = 3, .y = 2, .radius = 8}},
        .particles = {Particle{.x = (3 * 16) + 8, .y = (2 * 16) + 8, .radius = 2, .blend = Blend::MIX}},
        .fade = FadeState{.to_black = 0x8000}};
    const Style style{.lighting = Lighting{}, .particles = Particles{}, .bloom = Bloom{.threshold = 0}};
    for (const SDL_GPUTextureFormat format : FORMATS) {
        Presenter presenter = must(Presenter::create(gpu.device, format, static_cast<std::uint8_t>(clear)));
        const std::vector<std::uint8_t> shown =
            presented(gpu, format, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(
                    commands, screen, PLACES[0], renderer, palette,
                    wh::gpu::FrameEffects{.style = style, .inputs = &inputs, .global_illumination = true});
            });
        CHECK(first_difference(shown, expected_screen(PLACES[0], palette, clear), format) == "");
    }
}

TEST_CASE("global illumination with no lights takes the ambient light as lighting does", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    const Lighting lighting{.ambient = {128, 160, 200}, .back_share = 128, .most = 512};
    const EffectInputs inputs;
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = lighting}, inputs);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown =
        presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
    CHECK_FALSE(presenter.fallback_reason());
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination skips cascade passes with no active lights and keeps output exact", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const Style style{.lighting = lighting, .particles = Particles{}};
    EffectInputs dark;
    dark.particles = {Particle{.x = (8 * 16) + 8, .y = (5 * 16) + 8, .radius = 2}};
    dark.fade.to_black = 0x2000;
    const RgbaImage expected = resolved(target, planes, palette, style, dark);
    const auto expected_screen = expected_resolved_screen(expected, WHOLE_SCREEN);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw = [&](const EffectInputs& inputs) {
        const FrameEffects effects{
            .style = style, .inputs = &inputs, .global_illumination = true, .global_lighting = lighting};
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };

    const std::vector<std::uint8_t> empty = draw(dark);
    CHECK(first_difference(empty, expected_screen, RC_SCREEN_FORMAT) == "");
    EffectInputs inert = dark;
    inert.lights = {Light{.x = 3, .y = 8, .radius = 0}, Light{.x = 3, .y = 8, .radius = 8, .strength = 0}};
    CHECK(draw(inert) == empty);
    EffectInputs far = dark;
    far.lights = {Light{.x = 1000, .y = 1000, .radius = 8}};
    CHECK(draw(far) == empty);

    // A no-light frame does not overwrite the cascade atlases: the last
    // active-light entries stay intact because the passes were skipped.
    EffectInputs active;
    active.lights = {Light{.x = 3, .y = 8, .radius = 8}};
    static_cast<void>(draw(active));
    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
    REQUIRE(raw != nullptr);
    const std::vector<std::uint8_t> before = read_back(gpu, raw, 240, 1, 8);
    static_cast<void>(draw(dark));
    CHECK(read_back(gpu, raw, 240, 1, 8) == before);
    // Off-screen-only lights are not active either: their draw skips the
    // cascade passes and leaves the atlases untouched.
    static_cast<void>(draw(far));
    CHECK(read_back(gpu, raw, 240, 1, 8) == before);

    // One, four and thirty-two active lights draw bit for bit deterministically,
    // in both the screen and the row-major cascade atlases.
    for (const std::size_t count : {std::size_t{1}, std::size_t{4}, std::size_t{32}}) {
        CAPTURE(count);
        EffectInputs many;
        for (std::size_t index = 0; index < count; ++index) {
            many.lights.push_back(Light{.x = static_cast<std::int32_t>((index * 5) % SCREEN_WIDTH),
                                        .y = static_cast<std::int32_t>((index * 3) % SCREEN_HEIGHT),
                                        .radius = 8});
        }

        const std::vector<std::uint8_t> first = draw(many);
        SDL_GPUTexture* low = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
        SDL_GPUTexture* high = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 1);
        REQUIRE(low != nullptr);
        REQUIRE(high != nullptr);
        const std::vector<std::uint8_t> low_first = read_back(gpu, low, 1024, 2, 8);
        const std::vector<std::uint8_t> high_first = read_back(gpu, high, 1024, 2, 8);
        CHECK(draw(many) == first);
        CHECK(read_back(gpu, low, 1024, 2, 8) == low_first);
        CHECK(read_back(gpu, high, 1024, 2, 8) == high_first);
    }
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination lights the world near a light, falls off and casts shadows behind a caster", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 3, .y = 8, .radius = 8, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    constexpr std::int32_t AMBIENT = 127;
    constexpr std::int32_t NEAR_X = 3;
    constexpr std::int32_t PROBE_X = 22;
    constexpr std::int32_t PROBE_Y = 8;
    constexpr ClipRect WALL{.left = 12, .top = 0, .right = 16, .bottom = SCREEN_HEIGHT};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& renderer) {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };

    const GPURenderer open = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    const std::vector<std::uint8_t> lit = draw(open);
    const auto near = screen_channel(lit, NEAR_X, PROBE_Y);
    const auto probe = screen_channel(lit, PROBE_X, PROBE_Y);
    CHECK(near.at(0) > AMBIENT);
    CHECK(probe.at(0) > AMBIENT);
    CHECK(near.at(0) > probe.at(0));

    const GPURenderer walled = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT, WALL);
    const std::vector<std::uint8_t> blocked = draw(walled);
    const auto shadowed = screen_channel(blocked, PROBE_X, PROBE_Y);
    CHECK(shadowed.at(0) == AMBIENT);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination draws the same frame twice and fits its cascades again for another size", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& renderer, const ClipRect& place) {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, place, renderer, palette, effects);
        });
    };

    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    const std::vector<std::uint8_t> first = draw(renderer, WHOLE_SCREEN);
    const std::vector<std::uint8_t> second = draw(renderer, WHOLE_SCREEN);
    CHECK(first == second);
    const GPURenderer smaller = rc_scene(gpu, 15, 11);
    static_cast<void>(draw(smaller, {.left = 0, .top = 0, .right = 15, .bottom = 11}));
    const std::vector<std::uint8_t> again = draw(renderer, WHOLE_SCREEN);
    CHECK(again == first);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination refused falls back to the full-colour lighting with a reason", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const Style style{.lighting = lighting};
    const RgbaImage expected = resolved(target, planes, palette, style, inputs);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    wh::gpu::testing::PresenterAccess::refuse_global_illumination_textures(presenter);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&] {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };
    for (int frame = 0; frame < 2; ++frame) {
        INFO("frame " << frame);
        if (frame == 1) {
            wh::gpu::testing::PresenterAccess::allow_textures(presenter);
        }

        const std::vector<std::uint8_t> shown = draw();
        CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
        CHECK(presenter.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(presenter.fallback_reason());
    }

    // With global illumination off, the ordinary lighting still draws.
    const std::vector<std::uint8_t> off =
        presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette,
                                  {.style = style, .inputs = &inputs});
        });
    CHECK(first_difference(off, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
}

TEST_CASE("a failed global illumination picture allocation keeps the full-colour lighting path", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const Style style{.lighting = lighting};
    const RgbaImage expected = resolved(target, planes, palette, style, inputs);
    const FrameEffects effects = rc_effects(inputs, lighting);
    for (const int allowed : {1}) {
        INFO("integer textures allowed before failure: " << allowed);
        Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        wh::gpu::testing::PresenterAccess::refuse_picture_after(presenter, allowed);
        const auto draw = [&] {
            return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
            });
        };
        for (int frame = 0; frame < 2; ++frame) {
            INFO("frame " << frame);
            if (frame == 1) {
                wh::gpu::testing::PresenterAccess::allow_textures(presenter);
            }

            const std::vector<std::uint8_t> shown = draw();
            CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
            CHECK(presenter.global_illumination_fallback_reason() == "radiance cascade allocation failed");
            CHECK_FALSE(presenter.fallback_reason());
        }
    }
}

TEST_CASE("global illumination off draws the lighting as resolved() does", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const Style style{.lighting = lighting};
    const RgbaImage expected = resolved(target, planes, palette, style, inputs);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const std::vector<std::uint8_t> shown =
        presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette,
                                  {.style = style, .inputs = &inputs});
        });
    CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination works with bloom and placement", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw = [&](std::optional<Bloom> bloom) {
        const FrameEffects effects = rc_effects(inputs, lighting, bloom);
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, PLACES[0], renderer, palette, effects);
        });
    };
    const std::vector<std::uint8_t> plain = draw(std::nullopt);
    const std::vector<std::uint8_t> bloomed = draw(Bloom{.threshold = 100, .cell = 1, .radius = 1, .strength = 256});
    CHECK(bloomed != plain);
    CHECK(screen_channel(bloomed, 0, 0) == std::array<std::uint8_t, 3>{BEFORE[0], BEFORE[1], BEFORE[2]});
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination blocks a caster even when a ray runs alongside a wall", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 40;
    constexpr std::int32_t HEIGHT = 17;
    constexpr std::int32_t AMBIENT = 127;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 28, .y = 8, .radius = 10, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    // A wall alongside the ray, ending at a perpendicular blocker before the
    // light, with a gap between them.
    const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                                 {ClipRect{.left = 5, .top = 3, .right = 14, .bottom = 4},
                                                  ClipRect{.left = 15, .top = 0, .right = 16, .bottom = HEIGHT}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        });
    CHECK(colour_in(shown, WIDTH, 4, 4).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 10, 4).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 4, 8).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 28, 8).at(0) > AMBIENT);
}

TEST_CASE("global illumination mirrors around a centred caster", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 32;
    constexpr std::int32_t HEIGHT = 17;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 8, .y = 8, .radius = 8}, Light{.x = 23, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 15, .top = 0, .right = 17, .bottom = HEIGHT}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        });
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH / 2; ++x) {
            CAPTURE(x, y);
            const auto left = colour_in(shown, WIDTH, x, y);
            const auto right = colour_in(shown, WIDTH, (WIDTH - 1) - x, y);
            // The trigonometric directions may round one 8-bit step apart.
            const auto apart = [](std::uint8_t a, std::uint8_t b) {
                return a > b ? static_cast<int>(a) - static_cast<int>(b) : static_cast<int>(b) - static_cast<int>(a);
            };
            CHECK(apart(left.at(0), right.at(0)) <= 1);
            CHECK(apart(left.at(1), right.at(1)) <= 1);
            CHECK(apart(left.at(2), right.at(2)) <= 1);
        }
    }
}

TEST_CASE("global illumination with many overlapping bright lights and occlusion has no overflow NaNs", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t AMBIENT = 127;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        256, Light{.x = 3, .y = 8, .radius = 8, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    constexpr ClipRect WALL{.left = 12, .top = 0, .right = 16, .bottom = SCREEN_HEIGHT};
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& renderer) {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };
    const GPURenderer open = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    const GPURenderer walled = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT, WALL);
    const std::vector<std::uint8_t> lit = draw(open);
    const std::vector<std::uint8_t> blocked = draw(walled);
    CHECK(screen_channel(lit, 3, 8).at(0) > AMBIENT);
    const auto open_probe = screen_channel(lit, 22, 8).at(0);
    const auto shadowed = screen_channel(blocked, 22, 8).at(0);
    CHECK(open_probe > shadowed);
    CHECK(shadowed >= AMBIENT);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination takes its ambient lighting from the style when it is present", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting style_lighting{.ambient = {140, 150, 160}, .back_share = 200, .most = 600};
    const Lighting global_lighting{.ambient = {256, 128, 200}, .back_share = 32, .most = 900};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const EffectInputs inputs;
    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = style_lighting}, inputs);
    const RgbaImage global = resolved(target, planes, palette, Style{.lighting = global_lighting}, inputs);
    REQUIRE(expected.pixels != global.pixels);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects{.style = Style{.lighting = style_lighting},
                               .inputs = &inputs,
                               .global_illumination = true,
                               .global_lighting = global_lighting};
    const std::vector<std::uint8_t> shown =
        presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
    CHECK(first_difference(shown, expected_resolved_screen(global, WHOLE_SCREEN), RC_SCREEN_FORMAT) != "");
}

TEST_CASE("global illumination allocations fail after the ordinary game image and bloom are prepared", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr Bloom BLOOM{.threshold = 100, .cell = 4, .radius = 1, .strength = 256};
    const std::int32_t columns = wh::renderer::gpu::grid_cells(SCREEN_WIDTH, BLOOM.cell);
    const std::int32_t rows = wh::renderer::gpu::grid_cells(SCREEN_HEIGHT, BLOOM.cell);
    constexpr std::size_t IMAGE_BYTES =
        static_cast<std::size_t>(SCREEN_WIDTH) * static_cast<std::size_t>(SCREEN_HEIGHT) * 8;
    const std::size_t grid_bytes = static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows) * 16;
    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const Style style{.lighting = lighting, .bloom = BLOOM};
    const RgbaImage expected = resolved(target, planes, palette, style, inputs);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    wh::gpu::testing::PresenterAccess::constrain_textures(presenter, (2 * IMAGE_BYTES) + (2 * grid_bytes) + 1);
    const FrameEffects effects{
        .style = style, .inputs = &inputs, .global_illumination = true, .global_lighting = lighting};
    const std::vector<std::uint8_t> shown =
        presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
    CHECK(presenter.global_illumination_fallback_reason() == "texture budget exceeded");
    CHECK_FALSE(presenter.fallback_reason());
    wh::gpu::testing::PresenterAccess::allow_textures(presenter);
}

TEST_CASE("global illumination checks the final step of a ray for a caster", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 40;
    constexpr std::int32_t HEIGHT = 24;
    constexpr std::int32_t AMBIENT = 127;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        64, Light{.x = 23, .y = 9, .radius = 1, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 23, .top = 0, .right = 24, .bottom = HEIGHT}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& scene) {
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, scene,
                                      palette, effects);
            });
    };
    const std::vector<std::uint8_t> shown = draw(renderer);
    CHECK(colour_in(shown, WIDTH, 0, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 1, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 2, 0).at(0) == AMBIENT);

    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
    SDL_GPUTexture* final_raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 1);
    REQUIRE(raw != nullptr);
    REQUIRE(final_raw != nullptr);
    const auto raw_entries = [&] { return read_back(gpu, raw, 480, 1, 8); };
    const auto final_entries = [&] { return read_back(gpu, final_raw, 480, 1, 8); };
    const std::vector<std::uint8_t> blocked_entries = raw_entries();
    const std::vector<std::uint8_t> blocked_final = final_entries();
    // Row-major cascade 0 (10 by 6 probes, 8 rays): entries 40, 41 and 47 are
    // rays 0, 1 and 7 of probe (21.5, 1.5); they cross the wall column and end
    // blocked. Without the wall the same rays reach the end of the merged path
    // with full transmittance.
    for (const std::int32_t entry : {40, 41, 47}) {
        CAPTURE(entry);
        const std::size_t at = static_cast<std::size_t>(entry) * 8;
        CHECK(blocked_entries.at(at + 6) == 0);
        CHECK(blocked_entries.at(at + 7) == 0);
    }
    // Cascade 1 (5 by 3 probes, 32 rays) entry 1 is probe (3.5, 3.5)'s ray 1
    // over [4, 20); it first reaches the wall during its final step, guarding
    // the final-step check.
    CHECK(blocked_final.at(8 + 6) == 0);
    CHECK(blocked_final.at(8 + 7) == 0);

    const GPURenderer unobstructed = rc_blocks_scene(gpu, WIDTH, HEIGHT, {});
    static_cast<void>(draw(unobstructed));
    const std::vector<std::uint8_t> open_entries = raw_entries();
    const std::vector<std::uint8_t> open_final = final_entries();
    for (const std::int32_t entry : {40, 41, 47}) {
        CAPTURE(entry);
        const std::size_t at = static_cast<std::size_t>(entry) * 8;
        CHECK(open_entries.at(at + 6) == 0);
        CHECK(open_entries.at(at + 7) == 0x3c);
    }
    CHECK(open_final.at(8 + 6) == 0);
    CHECK(open_final.at(8 + 7) == 0x3c);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination mirrors walls around a probe", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 32;
    constexpr std::int32_t HEIGHT = 17;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 6}, Light{.x = 28, .y = 8, .radius = 6}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                                 {ClipRect{.left = 14, .top = 0, .right = 15, .bottom = HEIGHT},
                                                  ClipRect{.left = 17, .top = 0, .right = 18, .bottom = HEIGHT}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        });
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH / 2; ++x) {
            CAPTURE(x, y);
            const auto left = colour_in(shown, WIDTH, x, y);
            const auto right = colour_in(shown, WIDTH, (WIDTH - 1) - x, y);
            const auto apart = [](std::uint8_t a, std::uint8_t b) {
                return a > b ? static_cast<int>(a) - static_cast<int>(b) : static_cast<int>(b) - static_cast<int>(a);
            };
            CHECK(apart(left.at(0), right.at(0)) <= 1);
            CHECK(apart(left.at(1), right.at(1)) <= 1);
            CHECK(apart(left.at(2), right.at(2)) <= 1);
        }
    }
}

TEST_CASE("global illumination blocks a ray that crosses a caster between steps", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 40;
    constexpr std::int32_t HEIGHT = 24;
    constexpr std::int32_t AMBIENT = 127;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        64, Light{.x = 21, .y = 13, .radius = 1, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 20, .top = 13, .right = 21, .bottom = 14}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& scene) {
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, scene,
                                      palette, effects);
            });
    };
    const std::vector<std::uint8_t> shown = draw(renderer);
    CHECK(colour_in(shown, WIDTH, 0, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 1, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 2, 0).at(0) == AMBIENT);

    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
    REQUIRE(raw != nullptr);
    const auto raw_entries = [&] { return read_back(gpu, raw, 480, 1, 8); };
    const std::vector<std::uint8_t> blocked_entries = raw_entries();
    // Row-major cascade 0 entries 202, 279 and 284 cross the single caster
    // pixel between sample steps, so their transmittance stays zero; with the
    // caster absent they reach the merged path's end with full transmittance.
    for (const std::int32_t entry : {202, 279, 284}) {
        CAPTURE(entry);
        const std::size_t at = static_cast<std::size_t>(entry) * 8;
        CHECK(blocked_entries.at(at + 6) == 0);
        CHECK(blocked_entries.at(at + 7) == 0);
    }

    const GPURenderer unobstructed = rc_blocks_scene(gpu, WIDTH, HEIGHT, {});
    static_cast<void>(draw(unobstructed));
    const std::vector<std::uint8_t> open_entries = raw_entries();
    for (const std::int32_t entry : {202, 279, 284}) {
        CAPTURE(entry);
        const std::size_t at = static_cast<std::size_t>(entry) * 8;
        CHECK(open_entries.at(at + 6) == 0);
        CHECK(open_entries.at(at + 7) == 0x3c);
    }
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination does not accumulate a wall's own light before blocking it", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 16;
    constexpr std::int32_t HEIGHT = 16;
    constexpr std::int32_t AMBIENT = 127;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        64, Light{.x = 3, .y = 2, .radius = 1, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 3, .top = 0, .right = 4, .bottom = HEIGHT}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        });
    CHECK(colour_in(shown, WIDTH, 0, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 1, 0).at(0) == AMBIENT);
    CHECK(colour_in(shown, WIDTH, 2, 0).at(0) == AMBIENT);
}

TEST_CASE("global illumination dims land by the sky it sees and keeps the ambient floor", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 80;
    constexpr std::int32_t HEIGHT = 48;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto land_at = [&](std::initializer_list<ClipRect> walls, std::int32_t x, std::int32_t y) {
        const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT, walls);
        const std::vector<std::uint8_t> shown = presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT},
                                      renderer, palette, effects);
            });
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };

    const ClipRect floor{.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT};
    const int open = land_at({floor}, 12, 40);
    const int cave = land_at({floor, ClipRect{.left = 0, .top = 8, .right = WIDTH, .bottom = 24}}, 44, 40);
    const int overhang_edge = land_at({floor, ClipRect{.left = 24, .top = 8, .right = 72, .bottom = 24}}, 20, 40);
    const int overhang_middle = land_at({floor, ClipRect{.left = 24, .top = 8, .right = 72, .bottom = 24}}, 32, 40);
    const int pit = land_at({floor, ClipRect{.left = 24, .top = 8, .right = 32, .bottom = 40},
                             ClipRect{.left = 56, .top = 8, .right = 64, .bottom = 40}},
                            44, 40);
    const int thin_roof = land_at({floor, ClipRect{.left = 0, .top = 34, .right = WIDTH, .bottom = 35}}, 44, 40);
    const int tunnel = land_at({floor, ClipRect{.left = 0, .top = 24, .right = WIDTH, .bottom = 32}}, 44, 40);
    CAPTURE(open, cave, overhang_edge, overhang_middle, pit, thin_roof, tunnel);
    CHECK(open == 52);
    CHECK(cave == 32);
    CHECK(open - cave >= 20);
    CHECK(open > overhang_edge);
    CHECK(overhang_edge > overhang_middle);
    CHECK(overhang_middle > cave);
    CHECK(open > pit);
    CHECK(pit > cave);
    // A one-pixel roof still blocks the sky to the full shade; no wide blur
    // washes it out.
    CHECK(thin_roof == cave);
    CHECK(tunnel == cave);

    // An ambient already at the lighting's floor cannot be dimmed below it.
    const Lighting floored{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const FrameEffects floor_effects = rc_effects(inputs, floored);
    const auto floored_at = [&](std::initializer_list<ClipRect> walls, std::int32_t x, std::int32_t y) {
        const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT, walls);
        const std::vector<std::uint8_t> shown = presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT},
                                      renderer, palette, floor_effects);
            });
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };
    const int floor_open = floored_at({floor}, 12, 40);
    const int floor_cave = floored_at({floor, ClipRect{.left = 0, .top = 8, .right = WIDTH, .bottom = 24}}, 44, 40);
    CHECK(floor_open == 32);
    CHECK(floor_cave == 32);
}

TEST_CASE("global illumination sky shadows draw deterministically and refit for another size", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const GPURenderer scene = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                              {ClipRect{.left = 0, .top = 24, .right = WIDTH, .bottom = HEIGHT},
                                               ClipRect{.left = 8, .top = 0, .right = 40, .bottom = 8}});
    const auto draw = [&](const GPURenderer& renderer, std::int32_t width, std::int32_t height) {
        return presented_of(
            gpu, RC_SCREEN_FORMAT, width, height, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = width, .bottom = height},
                                      renderer, palette, effects);
            });
    };
    const std::vector<std::uint8_t> first = draw(scene, WIDTH, HEIGHT);
    const std::vector<std::uint8_t> second = draw(scene, WIDTH, HEIGHT);
    CHECK(first == second);

    const GPURenderer other = rc_blocks_scene(gpu, 32, 24,
                                              {ClipRect{.left = 0, .top = 16, .right = 32, .bottom = 24},
                                               ClipRect{.left = 4, .top = 0, .right = 28, .bottom = 4}});
    static_cast<void>(draw(other, 32, 24));
    const std::vector<std::uint8_t> again = draw(scene, WIDTH, HEIGHT);
    CHECK(again == first);
}

TEST_CASE("global illumination bloom glows around bright lights and existing bright pixels", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 32;
    constexpr std::int32_t HEIGHT = 24;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        64, Light{.x = 20, .y = 12, .radius = 3, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    Palette palette{};
    palette[1] = {.red = 255, .green = 255, .blue = 255};
    palette[2] = {.red = 128, .green = 128, .blue = 128};
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = PLACE, .colour = 2});
    frame.ops.emplace_back(Fill{.area = {.left = 4, .top = 4, .right = 5, .bottom = 5}, .colour = 1});
    frame.ops.emplace_back(Fill{.area = {.left = 28, .top = 0, .right = 32, .bottom = HEIGHT}, .colour = 0});
    CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(scene_commands.get(), frame));
    must(scene_commands.submit());

    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw = [&](std::optional<Bloom> bloom) {
        const FrameEffects effects = rc_effects(inputs, lighting, bloom);
        return presented_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT,
                            [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                return presenter.draw(commands, screen, PLACE, renderer, palette, effects);
                            });
    };
    const std::vector<std::uint8_t> plain = draw(std::nullopt);
    const std::vector<std::uint8_t> bloomed = draw(Bloom{.threshold = 180, .cell = 2, .radius = 4, .strength = 256});
    const auto channel = [&](const std::vector<std::uint8_t>& shown, std::int32_t x, std::int32_t y) {
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };
    CAPTURE(channel(plain, 5, 4), channel(bloomed, 5, 4), channel(plain, 16, 12), channel(bloomed, 16, 12),
            channel(plain, 8, 12), channel(bloomed, 8, 12));
    // Existing bright white pixel glows onto its dimmer neighbour.
    CHECK(channel(bloomed, 5, 4) > channel(plain, 5, 4));
    // The bright light's glow reaches outside its own footprint.
    CHECK(channel(bloomed, 8, 12) > channel(plain, 8, 12));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination keeps partial bottom sky cells open", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 80;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto floor_channel = [&](std::int32_t height, std::int32_t x, std::int32_t y) {
        const GPURenderer renderer =
            rc_blocks_scene(gpu, WIDTH, height, {ClipRect{.left = 0, .top = 40, .right = WIDTH, .bottom = height}});
        const std::vector<std::uint8_t> shown = presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, height, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = height},
                                      renderer, palette, effects);
            });
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };

    for (const std::int32_t height : {41, 44, 45}) {
        CAPTURE(height);
        CHECK(floor_channel(height, 12, 40) == 52);
        CHECK(floor_channel(height, 44, 40) == 52);
    }
}

TEST_CASE("global illumination shades roofed background while open sky and water keep their light", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 80;
    constexpr std::int32_t HEIGHT = 48;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& renderer) {
        return presented_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT,
                            [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                return presenter.draw(commands, screen, PLACE, renderer, palette, effects);
                            });
    };
    const auto channel = [&](const std::vector<std::uint8_t>& shown, std::int32_t x, std::int32_t y) {
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };

    // A roof across the upper half, a floor below: the backdrop between them
    // is enclosed, while the sky above the roof is open.
    const GPURenderer roofed = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                               {ClipRect{.left = 0, .top = 8, .right = WIDTH, .bottom = 24},
                                                ClipRect{.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT}});
    const std::vector<std::uint8_t> shown = draw(roofed);
    const int open_back = channel(shown, 12, 2);
    const int cave_back = channel(shown, 44, 30);
    CAPTURE(open_back, cave_back);
    CHECK(open_back == 207);
    CHECK(cave_back == 135);
    CHECK(open_back - cave_back >= 60);

    // An isolated narrow ridge does not darken the open backdrop around it.
    const GPURenderer ridge =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 40, .top = 8, .right = 41, .bottom = 40}});
    const std::vector<std::uint8_t> ridged = draw(ridge);
    const int beside_ridge = channel(ridged, 44, 30);
    const int open_sky = channel(ridged, 12, 2);
    CAPTURE(beside_ridge, open_sky);
    CHECK(open_sky == 207);
    // Only a few levels at most beside an isolated ridge: no dark outline.
    CHECK(std::abs(beside_ridge - open_sky) <= 8);

    // Water under the same roof stays at the full ambient light.
    GPURenderer water = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = PLACE, .colour = 1});
    std::vector<LayerMark> marks{{.first_op = 1, .layer = Layer::LAND}};
    frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 8, .right = WIDTH, .bottom = 24}, .colour = 2});
    frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT}, .colour = 2});
    marks.push_back({.first_op = frame.ops.size(), .layer = Layer::WATER});
    frame.ops.emplace_back(Fill{.area = {.left = 24, .top = 24, .right = 64, .bottom = 40}, .colour = 1});
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(water.draw(commands.get(), frame, marks));
    must(commands.submit());
    const std::vector<std::uint8_t> wet = draw(water);
    CHECK(channel(wet, 44, 30) == open_back);
    CHECK(channel(wet, 44, 30) > cave_back);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination resolves a roof edge's falloff at every pixel without cell steps", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 80;
    constexpr std::int32_t HEIGHT = 48;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT}, 1);
    rc_map_fill(map, {.left = 32, .top = 36, .right = WIDTH, .bottom = 38}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT);
    const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);

    // Across the roof edge the floor's shade at row 44 falls every pixel,
    // with no 8-pixel plateau and no jump: the finer sky grid and its cubic
    // reconstruction show the smooth falloff the coarse cell grid hid.
    int previous = static_cast<int>(colour_in(shown, WIDTH, 24, 44).at(0));
    CHECK(previous > 40);
    for (std::int32_t x = 25; x <= 39; ++x) {
        CAPTURE(x);
        const int current = static_cast<int>(colour_in(shown, WIDTH, x, 44).at(0));
        CHECK(current < previous);
        CHECK(previous - current <= 2);
        previous = current;
    }
    CHECK(previous == 32);
}

TEST_CASE("global illumination shades the background in a smooth falloff toward a diagonal ridge", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 80;
    constexpr std::int32_t HEIGHT = 48;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(WIDTH, HEIGHT);
    for (std::int32_t x = 20; x < 60; ++x) {
        const std::int32_t y = 8 + ((x - 20) * 3 / 4);
        rc_map_fill(map, {.left = x, .top = y, .right = x + 1, .bottom = y + 2}, 1);
    }
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT);
    const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);

    // Left of the diagonal ridge's terrain at row 32, the background darkens
    // smoothly all the way to the ridge instead of rebounding in coarse cells.
    int previous = static_cast<int>(colour_in(shown, WIDTH, 28, 32).at(0));
    CHECK(previous > 160);
    for (std::int32_t x = 29; x <= 42; ++x) {
        CAPTURE(x);
        const int current = static_cast<int>(colour_in(shown, WIDTH, x, 32).at(0));
        CHECK(current < previous);
        CHECK(previous - current <= 8);
        previous = current;
    }
    CHECK(previous < 150);
}

TEST_CASE("global illumination sky shadows stay fixed to the map when the view pans a pixel at a time", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW = 48;
    constexpr std::int32_t MAP = 96;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP, MAP);
    rc_map_fill(map, {.left = 0, .top = 72, .right = MAP, .bottom = MAP}, 1);
    rc_map_fill(map, {.left = 24, .top = 40, .right = 72, .bottom = 48}, 1);

    const std::int32_t view_top = 32;
    std::vector<std::vector<std::uint8_t>> frames;
    for (std::int32_t view_left = 12; view_left <= 20; ++view_left) {
        CAPTURE(view_left);
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, view_top, VIEW, VIEW);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, view_top);
        const FrameEffects effects = rc_effects(inputs, lighting);
        const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);
        const std::vector<std::uint8_t> again = rc_draw_view(gpu, presenter, renderer, palette, effects);
        CHECK(shown == again);
        frames.push_back(shown);
    }

    // Each map pixel has the same shade in every pan: no view-relative cells or
    // aliasing shimmer.
    for (std::size_t step = 1; step < frames.size(); ++step) {
        const std::vector<std::uint8_t>& before = frames.at(step - 1);
        const std::vector<std::uint8_t>& after = frames.at(step);
        for (std::int32_t y = 0; y < VIEW; ++y) {
            for (std::int32_t x = 1; x < VIEW; ++x) {
                INFO("step " << step << ", pixel " << x << ", " << y);
                CHECK(colour_in(after, VIEW, x - 1, y) == colour_in(before, VIEW, x, y));
            }
        }
    }

    // The samples cover the open top, the enclosed cave interior and its floor.
    const std::vector<std::uint8_t>& shown = frames.front();
    const int open_sky = colour_in(shown, VIEW, 12, 2).at(0);
    const int cave_back = colour_in(shown, VIEW, 24, 24).at(0);
    const int cave_floor = colour_in(shown, VIEW, 24, 44).at(0);
    CAPTURE(open_sky, cave_back, cave_floor);
    CHECK(open_sky == 207);
    CHECK(cave_back < open_sky - 20);
    CHECK(cave_floor < open_sky - 6);
    CHECK(cave_floor < cave_back);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination lights a destroyed-land crater backdrop while far sky and caves stay controlled",
          "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 64;
    constexpr std::int32_t HEIGHT = 48;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 96, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    Palette palette = rc_palette();
    palette[1] = {.red = 64, .green = 64, .blue = 64};
    palette[2] = {.red = 160, .green = 160, .blue = 160};
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));

    // Destroyed land leaves a crater between a left and right wall and above a
    // floor, exposing the backdrop through the hole. A crater explosion lights
    // that backdrop; a roof blocks the same light from an enclosed cave.
    const GPURenderer crater = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                               {ClipRect{.left = 0, .top = 24, .right = 24, .bottom = HEIGHT},
                                                ClipRect{.left = 32, .top = 24, .right = WIDTH, .bottom = HEIGHT},
                                                ClipRect{.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT}});
    const GPURenderer cave = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                             {ClipRect{.left = 0, .top = 8, .right = WIDTH, .bottom = 24},
                                              ClipRect{.left = 0, .top = 40, .right = WIDTH, .bottom = HEIGHT}});
    const EffectInputs dark;
    EffectInputs crater_light;
    crater_light.lights = {Light{.x = 27, .y = 28, .radius = 12, .colour = {255, 255, 255}, .strength = 256}};
    EffectInputs above_cave;
    above_cave.lights = {Light{.x = 27, .y = 4, .radius = 12, .colour = {255, 255, 255}, .strength = 256}};
    const auto draw = [&](const GPURenderer& renderer, const FrameEffects& effects) {
        return presented_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT,
                            [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                return presenter.draw(commands, screen, PLACE, renderer, palette, effects);
                            });
    };
    const auto draw_lit = [&](const GPURenderer& renderer, const EffectInputs& inputs) {
        return draw(renderer, rc_effects(inputs, lighting));
    };
    const auto px = [&](const std::vector<std::uint8_t>& shown, std::int32_t x, std::int32_t y) {
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };

    const std::vector<std::uint8_t> crater_lit = draw_lit(crater, crater_light);
    const std::vector<std::uint8_t> crater_dark = draw_lit(crater, dark);
    const std::vector<std::uint8_t> cave_lit = draw_lit(cave, above_cave);
    const std::vector<std::uint8_t> cave_dark = draw_lit(cave, dark);

    // The exposed crater backdrop near the light is clearly brighter than the
    // unlit backdrop and than the old 192/256 background share.
    const int crater_near = px(crater_lit, 27, 28);
    const int crater_near_dark = px(crater_dark, 27, 28);
    const int crater_edge = px(crater_lit, 30, 28);
    const int crater_edge_dark = px(crater_dark, 30, 28);
    CAPTURE(crater_near, crater_near_dark, crater_edge, crater_edge_dark);
    CHECK(crater_near >= 85);
    CHECK(crater_near - crater_near_dark >= 30);
    CHECK(crater_edge >= 81);
    CHECK(crater_edge - crater_edge_dark >= 27);

    // Sky far from the light and roofed cave backdrop stay controlled: tiny
    // spill far away, and no light leaking through the roof into the cave.
    const int sky_far = px(crater_lit, 4, 4);
    const int sky_far_dark = px(crater_dark, 4, 4);
    const int cave_back = px(cave_lit, 32, 32);
    const int cave_back_dark = px(cave_dark, 32, 32);
    CAPTURE(sky_far, sky_far_dark, cave_back, cave_back_dark);
    CHECK(sky_far <= sky_far_dark + 4);
    CHECK(sky_far < 70);
    CHECK(cave_back == cave_back_dark);
    CHECK(cave_back < crater_near);

    // Global illumination off keeps the ordinary resolved lighting byte for
    // byte on the same crater picture.
    IndexedSurface target(WIDTH, HEIGHT);
    LayerPlanes planes(WIDTH, HEIGHT);
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            const bool land = (y >= 24 && (x < 24 || x >= 32)) || y >= 40;
            target.put_pixel(x, y, land ? 2 : 1);
            planes.wrote(x, y, land ? Layer::LAND : Layer::BACK);
        }
    }
    const Style style{.lighting = lighting};
    const RgbaImage expected = resolved(target, planes, palette, style, crater_light);
    const std::vector<std::uint8_t> off = draw(crater, FrameEffects{.style = style, .inputs = &crater_light});
    CHECK(off == expected.pixels);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination traces off-screen roofs, opens with craters and ignores moving casters", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));

    SkyMap map = rc_sky_map(MAP_WIDTH, 80);
    const auto draw = [&](Presenter& shown_by, const SkyMap& terrain, std::initializer_list<ClipRect> objects = {}) {
        const GPURenderer renderer = rc_map_scene(gpu, terrain, VIEW_LEFT, VIEW_TOP, WIDTH, HEIGHT, objects);
        const EffectInputs inputs = rc_sky_inputs(terrain, VIEW_LEFT, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };
    const auto channel = [&](const std::vector<std::uint8_t>& shown, std::int32_t x, std::int32_t y) {
        return static_cast<int>(colour_in(shown, WIDTH, x, y).at(0));
    };

    // A roof entirely above the view still casts its shadow into it.
    const std::vector<std::uint8_t> open = draw(presenter, map);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);
    const std::vector<std::uint8_t> roofed = draw(presenter, map);
    CAPTURE(channel(open, 24, 16), channel(roofed, 24, 16));
    CHECK(channel(open, 24, 16) == 207);
    CHECK(channel(roofed, 24, 16) == 135);

    // A crater opening the roof beside the sample lets its sky return.
    rc_map_fill(map, {.left = 40, .top = 16, .right = 56, .bottom = 24}, 0);
    const std::vector<std::uint8_t> opened = draw(presenter, map);
    CAPTURE(channel(opened, 24, 16));
    CHECK(channel(opened, 24, 16) > channel(roofed, 24, 16));
    // Updating the cached terrain equals a fresh presenter rebuilding it.
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(opened == draw(fresh, map));

    // Moving objects are not part of the terrain mask and do not shade it.
    // The crater still lets sky reach the sample, so were the object a sky
    // caster covering the rays above it, the sample would darken.
    const std::vector<std::uint8_t> before_object = draw(presenter, map);
    const std::vector<std::uint8_t> with_object =
        draw(presenter, map, {ClipRect{.left = 0, .top = 0, .right = WIDTH, .bottom = 8}});
    CAPTURE(channel(opened, 24, 16), channel(before_object, 24, 16), channel(with_object, 24, 16));
    CHECK(channel(before_object, 24, 16) == channel(opened, 24, 16));
    CHECK(channel(with_object, 24, 16) == channel(before_object, 24, 16));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("a cancelled sky terrain upload is sent again on the next draw", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, VIEW_LEFT, VIEW_TOP, WIDTH, HEIGHT);
    const EffectInputs inputs = rc_sky_inputs(map, VIEW_LEFT, VIEW_TOP);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const ClipRect whole{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));

    // Record the first terrain upload into a command buffer that is then
    // cancelled, leaving its texture uninitialized.
    {
        const GPUTexture cancelled_screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
        const CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(presenter.draw(commands, {.texture = cancelled_screen.get(), .width = WIDTH, .height = HEIGHT}, whole,
                            renderer, palette, effects));
    }

    // Retrying the same map revision submits a fresh upload, matching a
    // presenter that never saw the cancelled one.
    const GPUTexture shown_screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
    {
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(presenter.draw(commands, {.texture = shown_screen.get(), .width = WIDTH, .height = HEIGHT}, whole,
                            renderer, palette, effects));
        must(commands.submit());
    }
    const std::vector<std::uint8_t> shown = read_back(gpu, shown_screen.get(), WIDTH, HEIGHT, CHANNELS);

    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const GPUTexture expected_screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
    {
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(fresh.draw(commands, {.texture = expected_screen.get(), .width = WIDTH, .height = HEIGHT}, whole, renderer,
                        palette, effects));
        must(commands.submit());
    }
    const std::vector<std::uint8_t> expected = read_back(gpu, expected_screen.get(), WIDTH, HEIGHT, CHANNELS);
    CHECK(colour_in(expected, WIDTH, 24, 16).at(0) == 135);
    CHECK(shown == expected);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("a cancelled terrain resize is reuploaded when the map reverts to its old shape", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    constexpr std::int32_t OTHER_WIDTH = 112;
    constexpr std::int32_t OTHER_HEIGHT = 96;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);
    SkyMap resized = rc_sky_map(OTHER_WIDTH, OTHER_HEIGHT);
    rc_map_fill(resized, {.left = 0, .top = 24, .right = OTHER_WIDTH, .bottom = 36}, 1);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const ClipRect whole{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const auto draw = [&](Presenter& shown_by, const SkyMap& terrain_map, bool submit = true) {
        const GPURenderer renderer = rc_map_scene(gpu, terrain_map, VIEW_LEFT, VIEW_TOP, WIDTH, HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(terrain_map, VIEW_LEFT, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        if (!submit) {
            const GPUTexture screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
            const CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(shown_by.draw(commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, whole, renderer,
                               palette, effects));
            return std::vector<std::uint8_t>{};
        }
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };

    const std::vector<std::uint8_t> initial = draw(presenter, map);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 1);

    // A cancelled resize recreates the live GPU textures at the new shape;
    // reverting to the old map must upload it whole rather than trust the old
    // CPU shadow against the new texture.
    CHECK(draw(presenter, resized, false).empty());
    const std::vector<std::uint8_t> reverted = draw(presenter, map);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(reverted == initial);
    CHECK(reverted == draw(fresh, map));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 2);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("a cancelled full terrain upload is reuploaded when the map reverts to its old bytes", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);
    SkyMap filled = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(filled, {.left = 0, .top = 0, .right = MAP_WIDTH, .bottom = MAP_HEIGHT}, 1);
    filled.revision = map.revision + 1;
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const ClipRect whole{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const auto draw = [&](Presenter& shown_by, const SkyMap& terrain_map, bool submit = true) {
        const GPURenderer renderer = rc_map_scene(gpu, terrain_map, VIEW_LEFT, VIEW_TOP, WIDTH, HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(terrain_map, VIEW_LEFT, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        if (!submit) {
            const GPUTexture screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
            const CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(shown_by.draw(commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, whole, renderer,
                               palette, effects));
            return std::vector<std::uint8_t>{};
        }
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };

    const std::vector<std::uint8_t> initial = draw(presenter, map);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 1);

    // A cancelled whole-map upload cycles the same-size texture; reverting to
    // the old bytes must still upload the whole map.
    CHECK(draw(presenter, filled, false).empty());
    const std::vector<std::uint8_t> reverted = draw(presenter, map);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(reverted == initial);
    CHECK(reverted == draw(fresh, map));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 2);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination sky cache reuses panned views and commits edits only when submitted", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);
    const auto draw = [&](Presenter& shown_by, std::int32_t view_left, bool submit = true) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, VIEW_TOP, WIDTH, HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        if (!submit) {
            const GPUTexture screen = make_screen_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT);
            const CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(shown_by.draw(commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT},
                               {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer, palette, effects));
            return std::vector<std::uint8_t>{};
        }
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };

    const std::vector<std::uint8_t> first = draw(presenter, VIEW_LEFT);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);
    // A one-pixel pan reuses the whole-map cached sky cells.
    const std::vector<std::uint8_t> panned = draw(presenter, VIEW_LEFT + 1);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);
    CHECK(panned == draw(fresh, VIEW_LEFT + 1));
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);

    // A crater edit changes the terrain revision and rebuilds the cache.
    rc_map_fill(map, {.left = 40, .top = 16, .right = 56, .bottom = 24}, 0);
    const std::vector<std::uint8_t> crater = draw(presenter, VIEW_LEFT);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 2);
    CHECK(crater != first);
    Presenter crater_fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(crater == draw(crater_fresh, VIEW_LEFT));

    // A cancelled command buffer does not commit its terrain upload or sky
    // rebuild; the next submitted draw sends them again.
    rc_map_fill(map, {.left = 20, .top = 16, .right = 36, .bottom = 24}, 0);
    CHECK(draw(presenter, VIEW_LEFT, false).empty());
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 2);
    const std::vector<std::uint8_t> edited = draw(presenter, VIEW_LEFT);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 3);
    Presenter edited_fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(edited == draw(edited_fresh, VIEW_LEFT));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination incremental terrain edits update only affected terrain and sky work", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW_WIDTH = 96;
    constexpr std::int32_t VIEW_HEIGHT = 64;
    constexpr std::int32_t MAP_WIDTH = 1024;
    constexpr std::int32_t MAP_HEIGHT = 768;
    constexpr std::int32_t VIEW_LEFT = 320;
    constexpr std::int32_t VIEW_TOP = 240;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 200, .right = MAP_WIDTH, .bottom = 232}, 1);
    const auto draw = [&](Presenter& shown_by, std::int32_t view_left, std::int32_t view_top) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, view_top, VIEW_WIDTH, VIEW_HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, view_top);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };

    const std::vector<std::uint8_t> initial = draw(presenter, VIEW_LEFT, VIEW_TOP);
    const std::int64_t whole_cells =
        ((static_cast<std::int64_t>(MAP_WIDTH) + 3) / 4) * ((static_cast<std::int64_t>(MAP_HEIGHT) + 3) / 4);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);
    CHECK(wh::gpu::testing::PresenterAccess::sky_cells_updated(presenter) == static_cast<std::uint64_t>(whole_cells));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 1);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploaded_bytes(presenter) ==
          static_cast<std::uint64_t>(MAP_WIDTH) * static_cast<std::uint64_t>(MAP_HEIGHT));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_copy_passes(presenter) == 1);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_upload_regions(presenter) == 3);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_last_row_pitch(presenter) % 256u == 0u);
    const std::uint64_t initial_hierarchy = wh::gpu::testing::PresenterAccess::terrain_hierarchy_bytes(presenter);
    CHECK(initial_hierarchy > 0);

    // A revision-only frame with identical bytes touches no GPU upload or sky
    // build and leaves the picture unchanged.
    ++map.revision;
    CHECK(draw(presenter, VIEW_LEFT, VIEW_TOP) == initial);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 1);
    CHECK(wh::gpu::testing::PresenterAccess::sky_cells_updated(presenter) == static_cast<std::uint64_t>(whole_cells));

    // A small crater edit uploads only its rectangle and hierarchy tiles and
    // updates only the sky cells whose rays can reach it.
    rc_map_fill(map, {.left = VIEW_LEFT + 40, .top = 200, .right = VIEW_LEFT + 48, .bottom = 232}, 0);
    const std::vector<std::uint8_t> edited = draw(presenter, VIEW_LEFT, VIEW_TOP);
    CHECK(edited != initial);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 2);
    const std::uint64_t updated_cells = wh::gpu::testing::PresenterAccess::sky_cells_updated(presenter);
    CAPTURE(updated_cells, whole_cells);
    CHECK(updated_cells > static_cast<std::uint64_t>(whole_cells));
    CHECK(updated_cells - static_cast<std::uint64_t>(whole_cells) < static_cast<std::uint64_t>(whole_cells) / 4);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploads(presenter) == 2);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploaded_bytes(presenter) ==
          (static_cast<std::uint64_t>(MAP_WIDTH) * static_cast<std::uint64_t>(MAP_HEIGHT)) +
              (std::uint64_t{8} * std::uint64_t{32}));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_copy_passes(presenter) == 2);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_upload_regions(presenter) == 6);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_last_row_pitch(presenter) == 256u);
    const std::uint64_t edited_hierarchy = wh::gpu::testing::PresenterAccess::terrain_hierarchy_bytes(presenter);
    CAPTURE(initial_hierarchy, edited_hierarchy);
    CHECK(edited_hierarchy > initial_hierarchy);
    CHECK(edited_hierarchy - initial_hierarchy < initial_hierarchy / 4);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(edited == draw(fresh, VIEW_LEFT, VIEW_TOP));
    SDL_GPUTexture* cached_sky = wh::gpu::testing::PresenterAccess::sky_texture(presenter);
    SDL_GPUTexture* fresh_sky = wh::gpu::testing::PresenterAccess::sky_texture(fresh);
    REQUIRE(cached_sky != nullptr);
    REQUIRE(fresh_sky != nullptr);
    constexpr std::int32_t SKY_ACROSS = MAP_WIDTH / 4;
    constexpr std::int32_t SKY_DOWN = MAP_HEIGHT / 4;
    CHECK(read_back(gpu, cached_sky, SKY_ACROSS, SKY_DOWN, 1) == read_back(gpu, fresh_sky, SKY_ACROSS, SKY_DOWN, 1));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination dirty terrain after panning matches a fresh presenter", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW_WIDTH = 160;
    constexpr std::int32_t VIEW_HEIGHT = 96;
    constexpr std::int32_t MAP_WIDTH = 1280;
    constexpr std::int32_t MAP_HEIGHT = 720;
    constexpr std::int32_t VIEW_LEFT = 400;
    constexpr std::int32_t VIEW_TOP = 300;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 320, .right = MAP_WIDTH, .bottom = 360}, 1);
    const auto draw = [&](Presenter& shown_by, std::int32_t view_left) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, VIEW_TOP, VIEW_WIDTH, VIEW_HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };
    static_cast<void>(draw(presenter, VIEW_LEFT));
    static_cast<void>(draw(presenter, VIEW_LEFT + 17));
    rc_map_fill(map, {.left = VIEW_LEFT + 80, .top = VIEW_TOP + 40, .right = VIEW_LEFT + 104, .bottom = VIEW_TOP + 64},
                0);
    const std::vector<std::uint8_t> cached = draw(presenter, VIEW_LEFT + 17);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const std::vector<std::uint8_t> expected = draw(fresh, VIEW_LEFT + 17);
    CHECK(cached == expected);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination sky cache falls back to a viewport grid for a huge map", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW = 16;
    constexpr std::int32_t MAP_WIDTH = ((2048 + 1) * 4);
    constexpr std::int32_t MAP_HEIGHT = 32;
    constexpr std::int32_t VIEW_LEFT = 100;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = VIEW_LEFT + 4, .top = 4, .right = VIEW_LEFT + 5, .bottom = 5}, 1);
    const auto draw = [&](Presenter& shown_by, std::int32_t view_left) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, 0, VIEW, MAP_HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };
    const std::vector<std::uint8_t> first = draw(presenter, VIEW_LEFT);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(first == draw(fresh, VIEW_LEFT));
    const std::vector<std::uint8_t> panned = draw(presenter, VIEW_LEFT + 1);
    Presenter fresh_pan = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(panned == draw(fresh_pan, VIEW_LEFT + 1));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("a cancelled full sky cache rebuild is rebuilt when the view returns", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW_WIDTH = 9;
    constexpr std::int32_t MAP_WIDTH = ((2048 + 1) * 4);
    constexpr std::int32_t MAP_HEIGHT = 32;
    constexpr std::int32_t VIEW_LEFT = 53;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = VIEW_LEFT + 4, .top = 4, .right = VIEW_LEFT + 5, .bottom = 5}, 1);
    const auto draw = [&](Presenter& shown_by, std::int32_t view_left, bool submit = true) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, 0, VIEW_WIDTH, MAP_HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        if (!submit) {
            const GPUTexture screen = make_screen_of(gpu, RC_SCREEN_FORMAT, VIEW_WIDTH, MAP_HEIGHT);
            const CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(shown_by.draw(commands, {.texture = screen.get(), .width = VIEW_WIDTH, .height = MAP_HEIGHT},
                               {.left = 0, .top = 0, .right = VIEW_WIDTH, .bottom = MAP_HEIGHT}, renderer, palette,
                               effects));
            return std::vector<std::uint8_t>{};
        }
        return rc_draw_view(gpu, shown_by, renderer, palette, effects);
    };

    static_cast<void>(draw(presenter, VIEW_LEFT));
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 1);
    // Moving one pixel changes the cached anchor but keeps the sky grid size.
    const std::vector<std::uint8_t> moved = draw(presenter, VIEW_LEFT + 1);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 2);

    // A cancelled rebuild back at the old anchor cycles the sky texture;
    // returning to the previous anchor must rebuild it instead of trusting the
    // stale cache entry left valid by the cancelled command buffer.
    CHECK(draw(presenter, VIEW_LEFT, false).empty());
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 2);
    const std::vector<std::uint8_t> returned = draw(presenter, VIEW_LEFT + 1);
    CHECK(wh::gpu::testing::PresenterAccess::sky_builds(presenter) == 3);
    CHECK(returned == moved);
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    CHECK(returned == draw(fresh, VIEW_LEFT + 1));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination shades readable marks by the sky enclosure without lighting or particles", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    constexpr std::int32_t ROW = 16;
    constexpr std::int32_t READABLE_X = 24;
    constexpr std::int32_t FRONT_X = 26;
    constexpr std::int32_t WATER_X = 28;
    constexpr std::int32_t WATER_SHADOW_X = 30;
    constexpr std::int32_t HUD_X = 32;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));

    SkyMap open_map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    SkyMap roofed_map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(roofed_map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);

    // The same grey palette pixel on each layer, at the same fully enclosed
    // or open-sky map cell.
    const GPURenderer scene = [&] {
        GPURenderer made = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
        FrameOps frame;
        frame.ops.emplace_back(Fill{.area = {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, .colour = 1});
        std::vector<LayerMark> marks;
        const auto add = [&](Layer layer, std::int32_t x) {
            marks.push_back({.first_op = frame.ops.size(), .layer = layer});
            frame.ops.emplace_back(Pixels{.pixels = {{.x = x, .y = ROW, .colour = 2}}});
        };
        add(Layer::READABLE, READABLE_X);
        add(Layer::FRONT, FRONT_X);
        add(Layer::WATER, WATER_X);
        add(Layer::WATER_SHADOW, WATER_SHADOW_X);
        add(Layer::HUD, HUD_X);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(made.draw(commands.get(), frame, marks));
        must(commands.submit());
        return made;
    }();

    const auto draw = [&](const SkyMap& map) {
        EffectInputs inputs = rc_sky_inputs(map, VIEW_LEFT, VIEW_TOP);
        // A particle on the readable pixel: neither ordinary lighting (its
        // ambient is 208/256, so world pixels dim to 52) nor the particle
        // may reach it; only the enclosure's sky shade can change its colour.
        inputs.particles = {Particle{.x = (READABLE_X * 16) + 8,
                                     .y = (ROW * 16) + 8,
                                     .radius = 1,
                                     .colour = {0, 255, 0},
                                     .strength = 256,
                                     .blend = Blend::MIX}};
        FrameEffects effects = rc_effects(inputs, lighting);
        effects.style.particles = Particles{};
        return rc_draw_view(gpu, presenter, scene, palette, effects);
    };
    const std::vector<std::uint8_t> open = draw(open_map);
    const std::vector<std::uint8_t> roofed = draw(roofed_map);

    // Open sky leaves readable marks at their palette colour; a fully
    // enclosed cell applies the same 96/256 sky shade as world pixels.
    CHECK(colour_in(open, WIDTH, READABLE_X, ROW) == std::array<std::uint8_t, 3>{64, 64, 64});
    CHECK(colour_in(roofed, WIDTH, READABLE_X, ROW) == std::array<std::uint8_t, 3>{40, 40, 40});
    // Front and HUD pixels take neither the sky shade nor lighting, while
    // water takes the world ambient but no sky shade, in open or enclosed sky.
    CHECK(colour_in(roofed, WIDTH, FRONT_X, ROW) == colour_in(open, WIDTH, FRONT_X, ROW));
    CHECK(colour_in(roofed, WIDTH, HUD_X, ROW) == colour_in(open, WIDTH, HUD_X, ROW));
    CHECK(colour_in(roofed, WIDTH, WATER_X, ROW) == colour_in(open, WIDTH, WATER_X, ROW));
    CHECK(colour_in(roofed, WIDTH, WATER_SHADOW_X, ROW) == colour_in(open, WIDTH, WATER_SHADOW_X, ROW));
    CHECK(static_cast<int>(colour_in(open, WIDTH, FRONT_X, ROW).at(0)) == 64);
    CHECK(static_cast<int>(colour_in(open, WIDTH, HUD_X, ROW).at(0)) == 64);
    CHECK(static_cast<int>(colour_in(open, WIDTH, WATER_X, ROW).at(0)) == 52);
    CHECK(static_cast<int>(colour_in(open, WIDTH, WATER_SHADOW_X, ROW).at(0)) == 52);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination shadows off-screen roofs from a padded-stride terrain view", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    constexpr std::int32_t MAP_WIDTH = 96;
    constexpr std::int32_t MAP_HEIGHT = 80;
    constexpr std::int32_t VIEW_LEFT = 24;
    constexpr std::int32_t VIEW_TOP = 40;
    constexpr std::int32_t STRIDE = 112;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 16, .right = MAP_WIDTH, .bottom = 24}, 1);

    // A padded view needs only the last row's bytes up to its width, with no
    // trailing padding after it.
    std::vector<std::uint8_t> padded((static_cast<std::size_t>(MAP_HEIGHT - 1) * static_cast<std::size_t>(STRIDE)) +
                                         static_cast<std::size_t>(MAP_WIDTH),
                                     0);
    for (std::int32_t y = 0; y < MAP_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < MAP_WIDTH; ++x) {
            padded.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(STRIDE)) + static_cast<std::size_t>(x)) =
                map.at(x, y);
        }
    }

    const GPURenderer renderer = rc_map_scene(gpu, map, VIEW_LEFT, VIEW_TOP, WIDTH, HEIGHT);
    EffectInputs inputs;
    inputs.sky = {.pixels = padded,
                  .width = MAP_WIDTH,
                  .height = MAP_HEIGHT,
                  .stride = STRIDE,
                  .revision = 1,
                  .left = VIEW_LEFT,
                  .top = VIEW_TOP};
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);
    CAPTURE(colour_in(shown, WIDTH, 24, 16).at(0));
    CHECK(colour_in(shown, WIDTH, 24, 16).at(0) == 135);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination sky rays do not overshoot their segment on solid ground", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 32;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 12, .right = WIDTH, .bottom = HEIGHT}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT);
    const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);

    // Solid ground's interior is inside its own land body, so its rays leave
    // once and see open sky: the mirror of the cell centred at (19.5, 19.5)
    // is as bright as itself.
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            INFO("pixel " << x << ", " << y);
            CHECK(colour_in(shown, WIDTH, x, y) == colour_in(shown, WIDTH, (WIDTH - 1) - x, y));
        }
    }

    CHECK(colour_in(shown, WIDTH, 20, 20).at(0) == 52);
    CHECK(colour_in(shown, WIDTH, (WIDTH - 1) - 20, 20) == colour_in(shown, WIDTH, 20, 20));
}

TEST_CASE("global illumination resolves a one-pixel roof at a partial map bottom cell", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 48;
    constexpr std::int32_t HEIGHT = 41;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 39, .right = WIDTH, .bottom = 40}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT);
    const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);

    // The clipped final cell is centred at y=40, directly under the roof at
    // y=39; it sees no sky, so the full-shade backdrop value is not leaked
    // into from the open cell above.
    const int bottom = static_cast<int>(colour_in(shown, WIDTH, 24, 40).at(0));
    CAPTURE(bottom);
    CHECK(bottom == 135);
}

TEST_CASE("global illumination classifies the entered cell identically across a wide map", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t MAP_WIDTH = 4120;
    constexpr std::int32_t HEIGHT = 13;
    constexpr std::int32_t VIEW = 16;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP_WIDTH, HEIGHT);
    // The same two-pixel roof pattern beside 4-pixel cells centred at
    // (497.5, 9.5) and (4097.5, 9.5): at 4097.5 an epsilon offset rounds
    // away in single precision.
    rc_map_fill(map, {.left = 497, .top = 9, .right = 498, .bottom = 10}, 1);
    rc_map_fill(map, {.left = 498, .top = 8, .right = 499, .bottom = 9}, 1);
    rc_map_fill(map, {.left = 4097, .top = 9, .right = 4098, .bottom = 10}, 1);
    rc_map_fill(map, {.left = 4098, .top = 8, .right = 4099, .bottom = 9}, 1);

    const auto draw_at = [&](std::int32_t view_left) {
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, 0, VIEW, HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, presenter, renderer, palette, effects);
    };
    const std::vector<std::uint8_t> near = draw_at(490);
    const std::vector<std::uint8_t> far = draw_at(4090);
    CHECK(near == far);
    const int shaded = static_cast<int>(colour_in(far, VIEW, 8, 10).at(0));
    CAPTURE(shaded);
    CHECK(shaded == 201);
}

TEST_CASE("global illumination keeps an enclosed map edge steady when panning outside it", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW = 48;
    constexpr std::int32_t MAP = 64;
    constexpr std::int32_t VIEW_HEIGHT = 32;
    constexpr std::int32_t VIEW_TOP = 32;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap map = rc_sky_map(MAP, MAP);
    rc_map_fill(map, {.left = 0, .top = 24, .right = MAP, .bottom = 32}, 1);

    std::vector<std::vector<std::uint8_t>> frames;
    for (std::int32_t view_left = -52; view_left <= -47; ++view_left) {
        CAPTURE(view_left);
        const GPURenderer renderer = rc_map_scene(gpu, map, view_left, VIEW_TOP, VIEW, VIEW_HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, view_left, VIEW_TOP);
        const FrameEffects effects = rc_effects(inputs, lighting);
        const std::vector<std::uint8_t> shown = rc_draw_view(gpu, presenter, renderer, palette, effects);
        frames.push_back(shown);
    }

    for (std::size_t step = 1; step < frames.size(); ++step) {
        const std::vector<std::uint8_t>& before = frames.at(step - 1);
        const std::vector<std::uint8_t>& after = frames.at(step);
        for (std::int32_t y = 0; y < VIEW_HEIGHT; ++y) {
            for (std::int32_t x = 1; x < VIEW; ++x) {
                INFO("step " << step << ", pixel " << x << ", " << y);
                CHECK(colour_in(after, VIEW, x - 1, y) == colour_in(before, VIEW, x, y));
            }
        }
    }

    const int edge = static_cast<int>(colour_in(frames.front(), VIEW, 24, 8).at(0));
    CAPTURE(edge);
    CHECK(edge < 207);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination mirrors sky rays at their 256-pixel endpoint", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 520;
    constexpr std::int32_t HEIGHT = 264;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap right_map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(right_map, {.left = WIDTH / 2, .top = 5, .right = WIDTH, .bottom = 6}, 1);
    SkyMap left_map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(left_map, {.left = 0, .top = 5, .right = WIDTH / 2, .bottom = 6}, 1);
    const auto draw_with = [&](const SkyMap& map) {
        const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT);
        const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, presenter, renderer, palette, effects);
    };
    const std::vector<std::uint8_t> right_roof = draw_with(right_map);
    const std::vector<std::uint8_t> left_roof = draw_with(left_map);

    std::int32_t mismatch_x = -1;
    std::int32_t mismatch_y = -1;
    int mismatch_right = -1;
    int mismatch_left = -1;
    for (std::int32_t y = 0; y < HEIGHT && mismatch_x < 0; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            const auto right = colour_in(right_roof, WIDTH, x, y);
            const auto left = colour_in(left_roof, WIDTH, (WIDTH - 1) - x, y);
            if (right != left) {
                mismatch_x = x;
                mismatch_y = y;
                mismatch_right = right.at(0);
                mismatch_left = left.at(0);
                break;
            }
        }
    }
    CAPTURE(mismatch_x, mismatch_y, mismatch_right, mismatch_left);
    CHECK(mismatch_x < 0);
    CHECK(static_cast<int>(colour_in(right_roof, WIDTH, 260, 261).at(0)) == 207);
    CHECK(static_cast<int>(colour_in(left_roof, WIDTH, 259, 261).at(0)) == 207);
}

TEST_CASE("global illumination bounds-checks a cascade probe's four corner pixels", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t HEIGHT = 16;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 17, .y = 2, .radius = 1, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const FrameEffects effects = rc_effects(inputs, lighting);

    const auto cascade_entries = [&](std::int32_t width) {
        Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        const GPURenderer renderer =
            rc_blocks_scene(gpu, width, HEIGHT, {ClipRect{.left = 17, .top = 0, .right = 18, .bottom = HEIGHT}});
        static_cast<void>(presented_of(
            gpu, RC_SCREEN_FORMAT, width, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = width, .bottom = HEIGHT},
                                      renderer, palette, effects);
            }));
        SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
        REQUIRE(raw != nullptr);
        return read_back(gpu, raw, 160, 1, 8);
    };

    // Probe (17.5, 1.5) is probe index (4, 0) of cascade 0 (4-pixel cells,
    // 8 rays). In an 18-pixel-wide picture its right corner column is out of
    // bounds; clamping would read the wall column 17 twice and exempt it.
    const std::vector<std::uint8_t> clipped = cascade_entries(18);
    const std::vector<std::uint8_t> wider = cascade_entries(20);
    constexpr std::int32_t PROBE_INDEX = 4;
    constexpr std::int32_t RAYS = 8;
    for (std::int32_t ray = 0; ray < RAYS; ++ray) {
        CAPTURE(ray);
        const std::size_t at = static_cast<std::size_t>((PROBE_INDEX * RAYS) + ray) * 8;
        for (std::size_t byte = 0; byte < 8; ++byte) {
            CHECK(clipped.at(at + byte) == wider.at(at + byte));
        }
    }
}

TEST_CASE("global illumination bounds a partial-edge probe's first step by its valid corners", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t HEIGHT = 16;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 15, .y = 6, .radius = 1, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const FrameEffects effects = rc_effects(inputs, lighting);

    const auto cascade_entries = [&](std::int32_t width) {
        Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        const GPURenderer renderer =
            rc_blocks_scene(gpu, width, HEIGHT, {ClipRect{.left = 17, .top = 3, .right = 18, .bottom = 4}});
        static_cast<void>(presented_of(
            gpu, RC_SCREEN_FORMAT, width, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = width, .bottom = HEIGHT},
                                      renderer, palette, effects);
            }));
        SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 0);
        REQUIRE(raw != nullptr);
        return read_back(gpu, raw, 160, 1, 8);
    };

    // Probe (17.5, 5.5) is index (4, 1) of cascade 0 (five probes across,
    // four down, eight rays). Its corner column x=18 is outside an
    // 18-pixel picture, but the valid corner pixels still bound its first
    // step so ray 3 matches the wider picture's entry.
    const std::vector<std::uint8_t> clipped = cascade_entries(18);
    const std::vector<std::uint8_t> wider = cascade_entries(20);
    constexpr std::int32_t PROBE_INDEX = 9;
    constexpr std::int32_t RAY = 3;
    const std::size_t at = static_cast<std::size_t>((PROBE_INDEX * 8) + RAY) * 8;
    for (std::size_t byte = 0; byte < 8; ++byte) {
        CAPTURE(byte);
        CHECK(clipped.at(at + byte) == wider.at(at + byte));
    }
}

TEST_CASE("global illumination validates a cascade step that crosses a distant caster", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SIDE = 64;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 0, .y = 0, .radius = 1}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_blocks_scene(gpu, SIDE, SIDE,
                                                 {ClipRect{.left = 14, .top = 27, .right = 15, .bottom = 28},
                                                  ClipRect{.left = 22, .top = 19, .right = 23, .bottom = 20},
                                                  ClipRect{.left = 22, .top = 43, .right = 23, .bottom = 44}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    static_cast<void>(presented_of(
        gpu, RC_SCREEN_FORMAT, SIDE, SIDE, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = SIDE, .bottom = SIDE}, renderer,
                                  palette, effects);
        }));

    // Row-major cascade 1 (8 by 8 probes, 32 rays, an atlas 1024 by 2 entries)
    // is in the ping-pong target's second tile. Probe (19.5, 27.5) is index
    // (2, 3), 26; its ray 16 crosses caster (14, 27) about ten pixels away, and
    // its transmittance must be zero.
    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 1);
    REQUIRE(raw != nullptr);
    constexpr std::int32_t ATLAS_WIDTH = 1024;
    constexpr std::int32_t ATLAS_HEIGHT = 2;
    const std::vector<std::uint8_t> entries = read_back(gpu, raw, ATLAS_WIDTH, ATLAS_HEIGHT, 8);
    constexpr std::int32_t PROBE_INDEX = (3 * 8) + 2;
    constexpr std::int32_t RAY = 16;
    const std::int32_t entry = (PROBE_INDEX * 32) + RAY;
    const std::size_t at = ((static_cast<std::size_t>(entry / ATLAS_WIDTH) * ATLAS_WIDTH) +
                            static_cast<std::size_t>(entry % ATLAS_WIDTH)) *
                           8;
    // The entry is (red, green, blue, transmittance), four half floats.
    CHECK(entries.at(at + 6) == 0);
    CHECK(entries.at(at + 7) == 0);
}

TEST_CASE("a refused sky terrain texture keeps ordinary lighting and later draws", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 9, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            const bool land = map.at(x, y) != 0;
            target.put_pixel(x, y, land ? 2 : 1);
            planes.wrote(x, y, land ? Layer::LAND : Layer::BACK);
        }
    }

    const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = lighting}, inputs);
    const auto expected_screen = expected_resolved_screen(expected, WHOLE_SCREEN);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    wh::gpu::testing::PresenterAccess::refuse_terrain_textures(presenter);
    const FrameEffects radiant{
        .style = Style{}, .inputs = &inputs, .global_illumination = true, .global_lighting = lighting};
    const auto draw = [&](const FrameEffects& effects) {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };
    for (int frame = 0; frame < 2; ++frame) {
        INFO("frame " << frame);
        if (frame == 1) {
            wh::gpu::testing::PresenterAccess::allow_textures(presenter);
        }

        const std::vector<std::uint8_t> shown = draw(radiant);
        CHECK(first_difference(shown, expected_screen, RC_SCREEN_FORMAT) == "");
        CHECK(presenter.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(presenter.fallback_reason());
    }

    const FrameEffects off{.style = Style{.lighting = lighting}, .inputs = &inputs};
    const std::vector<std::uint8_t> shown = draw(off);
    CHECK(first_difference(shown, expected_screen, RC_SCREEN_FORMAT) == "");
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination mirrors a one-pixel roof at a partial-row sky segment boundary", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 32;
    constexpr std::int32_t HEIGHT = 15;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap right_map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(right_map, {.left = 16, .top = 7, .right = 17, .bottom = 8}, 1);
    SkyMap left_map = rc_sky_map(WIDTH, HEIGHT);
    rc_map_fill(left_map, {.left = 15, .top = 7, .right = 16, .bottom = 8}, 1);
    SkyMap open_map = rc_sky_map(WIDTH, HEIGHT);
    const auto draw_with = [&](const SkyMap& map, const ClipRect& object) {
        const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, WIDTH, HEIGHT, {object});
        const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, presenter, renderer, palette, effects);
    };
    const ClipRect right_object{.left = 12, .top = 11, .right = 13, .bottom = 12};
    const ClipRect left_object{.left = 19, .top = 11, .right = 20, .bottom = 12};
    const std::vector<std::uint8_t> right = draw_with(right_map, right_object);
    const std::vector<std::uint8_t> left = draw_with(left_map, left_object);
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            INFO("pixel " << x << ", " << y);
            CHECK(colour_in(right, WIDTH, x, y) == colour_in(left, WIDTH, (WIDTH - 1) - x, y));
        }
    }

    const std::vector<std::uint8_t> open_right = draw_with(open_map, right_object);
    const std::vector<std::uint8_t> open_left = draw_with(open_map, left_object);
    CHECK(colour_in(right, WIDTH, 12, 11).at(0) < colour_in(open_right, WIDTH, 12, 11).at(0));
    CHECK(colour_in(left, WIDTH, 19, 11).at(0) < colour_in(open_left, WIDTH, 19, 11).at(0));
}

TEST_CASE("global illumination cascade rays own wide-picture start pixels symmetrically", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 9472;
    constexpr std::int32_t HEIGHT = 64;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{
                .x = 8991, .y = 28, .radius = 1024, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256},
            Light{.x = 8992,
                  .y = 28,
                  .radius = 1024,
                  .colour = {.red = 255, .green = 255, .blue = 255},
                  .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                                 {ClipRect{.left = 8977, .top = 28, .right = 8978, .bottom = 29},
                                                  ClipRect{.left = 8997, .top = 28, .right = 8998, .bottom = 29}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](const GPURenderer& scene) {
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, scene,
                                      palette, effects);
            });
    };
    static_cast<void>(draw(renderer));

    // Row-major cascade 1 (1184 by 8 probes, 32 rays, an atlas 1024 by 296
    // entries) is in the ping-pong target's second tile. Probe (8987.5, 27.5)
    // is index (1123, 3), 4675; rays 0 and 15 head symmetrically down-right
    // and down-left into the mirrored casters.
    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 1);
    REQUIRE(raw != nullptr);
    constexpr std::int32_t ATLAS_WIDTH = 1024;
    constexpr std::int32_t ATLAS_HEIGHT = 296;
    const auto entries = [&] { return read_back(gpu, raw, ATLAS_WIDTH, ATLAS_HEIGHT, 8); };
    const std::vector<std::uint8_t> blocked = entries();
    constexpr std::int32_t PROBE_INDEX = (3 * 1184) + 1123;
    const auto entry_at = [&](std::int32_t ray) {
        const std::int32_t entry = (PROBE_INDEX * 32) + ray;
        return ((static_cast<std::size_t>(entry / ATLAS_WIDTH) * ATLAS_WIDTH) +
                static_cast<std::size_t>(entry % ATLAS_WIDTH)) *
               8;
    };
    for (const std::int32_t ray : {0, 15}) {
        CAPTURE(ray);
        const std::size_t at = entry_at(ray);
        CHECK(blocked.at(at + 6) == 0);
        CHECK(blocked.at(at + 7) == 0);
    }

    // Without the casters both rays reach the interval with radiance.
    const GPURenderer open = rc_blocks_scene(gpu, WIDTH, HEIGHT, {});
    static_cast<void>(draw(open));
    const std::vector<std::uint8_t> clear = entries();
    for (const std::int32_t ray : {0, 15}) {
        CAPTURE(ray);
        const std::size_t at = entry_at(ray);
        CHECK(clear.at(at + 7) != 0);
    }
}

TEST_CASE("a refused sky visibility texture keeps the full-colour lighting path", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_target(renderer, target, planes);
    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = lighting}, inputs);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    wh::gpu::testing::PresenterAccess::refuse_sky_textures(presenter);
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&] {
        return presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette, effects);
        });
    };
    for (int frame = 0; frame < 2; ++frame) {
        INFO("frame " << frame);
        if (frame == 1) {
            wh::gpu::testing::PresenterAccess::allow_textures(presenter);
        }

        const std::vector<std::uint8_t> shown = draw();
        CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
        CHECK(presenter.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(presenter.fallback_reason());
    }
}

TEST_CASE("global illumination distance-field formats are bit-exact and fall back cleanly", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 24;
    constexpr std::int32_t HEIGHT = 17;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 5, .y = 8, .radius = 16, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const FrameEffects effects = rc_effects(inputs, lighting);
    for (const bool casterless : {false, true}) {
        CAPTURE(casterless);
        const GPURenderer renderer = [&] {
            if (casterless) {
                return rc_scene(gpu, WIDTH, HEIGHT);
            }
            return rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                   {ClipRect{.left = 10, .top = 0, .right = 11, .bottom = HEIGHT},
                                    ClipRect{.left = 3, .top = 12, .right = 9, .bottom = 13}});
        }();
        const auto draw = [&](Presenter& presenter) {
            return presented_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT,
                                [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                    return presenter.draw(commands, screen,
                                                          {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT},
                                                          renderer, palette, effects);
                                });
        };
        Presenter baseline = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        const std::vector<std::uint8_t> expected = draw(baseline);
        const SDL_GPUTextureFormat default_format = wh::gpu::testing::PresenterAccess::sdf_format(baseline);
        CAPTURE(static_cast<int>(default_format));
        CHECK(default_format != SDL_GPU_TEXTUREFORMAT_INVALID);
        for (const SDL_GPUTextureFormat format :
             {SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT}) {
            CAPTURE(static_cast<int>(format));
            if (!SDL_GPUTextureSupportsFormat(
                    gpu.device.get(), format, SDL_GPU_TEXTURETYPE_2D,
                    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ)) {
                continue;
            }
            Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
            wh::gpu::testing::PresenterAccess::force_sdf_format(presenter, format);
            CHECK(draw(presenter) == expected);
            CHECK(wh::gpu::testing::PresenterAccess::sdf_format(presenter) == format);
            CHECK_FALSE(presenter.global_illumination_fallback_reason());
            CHECK_FALSE(presenter.fallback_reason());
        }
    }
}

TEST_CASE("global illumination uses producer dirty hints and falls back to scanning", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t VIEW_WIDTH = 64;
    constexpr std::int32_t VIEW_HEIGHT = 48;
    constexpr std::int32_t MAP_WIDTH = 512;
    constexpr std::int32_t MAP_HEIGHT = 384;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 120, .right = MAP_WIDTH, .bottom = 152}, 1);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw = [&](std::optional<SkyDirtyRect> dirty) {
        const GPURenderer renderer = rc_map_scene(gpu, map, 128, 96, VIEW_WIDTH, VIEW_HEIGHT);
        EffectInputs inputs = rc_sky_inputs(map, 128, 96);
        inputs.sky.dirty = dirty;
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, presenter, renderer, palette, effects);
    };

    const std::vector<std::uint8_t> initial = draw(std::nullopt);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_scan_bytes(presenter) == 0);
    const std::uint64_t initial_passes = wh::gpu::testing::PresenterAccess::terrain_copy_passes(presenter);

    // One-step revision with a valid producer rectangle skips the full scan.
    rc_map_fill(map, {.left = 160, .top = 124, .right = 176, .bottom = 140}, 0);
    const std::vector<std::uint8_t> hinted = draw(SkyDirtyRect{.left = 160, .top = 124, .right = 176, .bottom = 140});
    CHECK(hinted != initial);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_scan_bytes(presenter) == 0);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_copy_passes(presenter) == initial_passes + 1);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploaded_bytes(presenter) ==
          (static_cast<std::uint64_t>(MAP_WIDTH) * static_cast<std::uint64_t>(MAP_HEIGHT)) +
              (std::uint64_t{16} * std::uint64_t{16}));

    // A skipped/distant producer revision falls back to scanning and ignores
    // the stale hint.
    rc_map_fill(map, {.left = 180, .top = 124, .right = 192, .bottom = 140}, 0);
    ++map.revision;
    const std::vector<std::uint8_t> scanned = draw(SkyDirtyRect{.left = 0, .top = 0, .right = 1, .bottom = 1});
    CHECK(scanned != hinted);
    CHECK(wh::gpu::testing::PresenterAccess::terrain_scan_bytes(presenter) ==
          static_cast<std::uint64_t>(MAP_WIDTH) * static_cast<std::uint64_t>(MAP_HEIGHT));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_uploaded_bytes(presenter) ==
          (static_cast<std::uint64_t>(MAP_WIDTH) * static_cast<std::uint64_t>(MAP_HEIGHT)) +
              (std::uint64_t{16} * std::uint64_t{16}) + (std::uint64_t{12} * std::uint64_t{16}));
    Presenter fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const GPURenderer check_renderer = rc_map_scene(gpu, map, 128, 96, VIEW_WIDTH, VIEW_HEIGHT);
    const EffectInputs check_inputs = rc_sky_inputs(map, 128, 96);
    CHECK(scanned == rc_draw_view(gpu, fresh, check_renderer, palette, rc_effects(check_inputs, lighting)));

    // A new map buffer reusing the presenter with identical dimensions must
    // scan even when its revision follows the old one and it carries a
    // partial hint.
    SkyMap next = rc_sky_map(MAP_WIDTH, MAP_HEIGHT);
    rc_map_fill(next, {.left = 0, .top = 100, .right = MAP_WIDTH, .bottom = 116}, 1);
    next.revision = map.revision + 1;
    const std::uint64_t scans_before_next = wh::gpu::testing::PresenterAccess::terrain_scan_bytes(presenter);
    const GPURenderer next_renderer = rc_map_scene(gpu, next, 128, 96, VIEW_WIDTH, VIEW_HEIGHT);
    EffectInputs next_inputs = rc_sky_inputs(next, 128, 96);
    next_inputs.sky.dirty = SkyDirtyRect{.left = 180, .top = 101, .right = 184, .bottom = 104};
    const std::vector<std::uint8_t> reused =
        rc_draw_view(gpu, presenter, next_renderer, palette, rc_effects(next_inputs, lighting));
    CHECK(wh::gpu::testing::PresenterAccess::terrain_scan_bytes(presenter) > scans_before_next);
    Presenter next_fresh = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const EffectInputs next_clean = rc_sky_inputs(next, 128, 96);
    const std::vector<std::uint8_t> next_expected =
        rc_draw_view(gpu, next_fresh, next_renderer, palette, rc_effects(next_clean, lighting));
    CHECK(reused == next_expected);
}

TEST_CASE("global illumination occupancy pyramid masks match the casters exactly", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 20;
    constexpr std::int32_t HEIGHT = 18;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 3, .y = 8, .radius = 8, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_blocks_scene(
        gpu, WIDTH, HEIGHT,
        {ClipRect{.left = 1, .top = 1, .right = 2, .bottom = 2}, ClipRect{.left = 5, .top = 3, .right = 6, .bottom = 4},
         ClipRect{.left = 17, .top = 15, .right = 18, .bottom = 16}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    static_cast<void>(presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, rc_effects(inputs, lighting));
        }));

    const SDL_GPUTextureFormat format = wh::gpu::testing::PresenterAccess::mask_format(presenter);
    CAPTURE(static_cast<int>(format));
    REQUIRE(format != SDL_GPU_TEXTUREFORMAT_INVALID);
    const int bytes_per_pixel = format == SDL_GPU_TEXTUREFORMAT_R16_UINT   ? 2
                                : format == SDL_GPU_TEXTUREFORMAT_R32_UINT ? 4
                                                                           : 8;
    const auto mask_at = [&](std::size_t level, std::int32_t across, std::int32_t down, std::int32_t x,
                             std::int32_t y) {
        SDL_GPUTexture* texture = wh::gpu::testing::PresenterAccess::mask_texture(presenter, level);
        REQUIRE(texture != nullptr);
        const std::vector<std::uint8_t> bytes = read_back(gpu, texture, across, down, bytes_per_pixel);
        const std::size_t at =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(across) + static_cast<std::size_t>(x)) *
            static_cast<std::size_t>(bytes_per_pixel);
        if (format == SDL_GPU_TEXTUREFORMAT_R16_UINT) {
            return static_cast<std::uint32_t>(bytes.at(at)) | (static_cast<std::uint32_t>(bytes.at(at + 1)) << 8);
        }

        if (format == SDL_GPU_TEXTUREFORMAT_R32_UINT) {
            return static_cast<std::uint32_t>(bytes.at(at)) | (static_cast<std::uint32_t>(bytes.at(at + 1)) << 8) |
                   (static_cast<std::uint32_t>(bytes.at(at + 2)) << 16) |
                   (static_cast<std::uint32_t>(bytes.at(at + 3)) << 24);
        }

        return static_cast<std::uint32_t>(bytes.at(at)) | (static_cast<std::uint32_t>(bytes.at(at + 1)) << 8);
    };

    // 4x4 pixel masks: 5 by 5 tiles.
    CHECK(mask_at(0, 5, 5, 0, 0) == (1u << 5));
    CHECK(mask_at(0, 5, 5, 1, 0) == (1u << 13));
    CHECK(mask_at(0, 5, 5, 4, 3) == (1u << 13));
    for (std::int32_t y = 0; y < 5; ++y) {
        for (std::int32_t x = 0; x < 5; ++x) {
            if ((x == 0 && y == 0) || (x == 1 && y == 0) || (x == 4 && y == 3)) {
                continue;
            }
            CHECK(mask_at(0, 5, 5, x, y) == 0u);
        }
    }

    // 16x16 masks of 4x4 children: 2 by 2 tiles.
    CHECK(mask_at(1, 2, 2, 0, 0) == ((1u << 0) | (1u << 1)));
    CHECK(mask_at(1, 2, 2, 1, 0) == (1u << 12));
    CHECK(mask_at(1, 2, 2, 0, 1) == 0u);
    CHECK(mask_at(1, 2, 2, 1, 1) == 0u);

    // 64x64 mask of 16x16 children: 1 by 1 tile.
    CHECK(mask_at(2, 1, 1, 0, 0) == ((1u << 0) | (1u << 1)));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination occupancy pyramid format fallbacks are bit-exact", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 24;
    constexpr std::int32_t HEIGHT = 17;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{
        .lights = {
            Light{.x = 5, .y = 8, .radius = 16, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                                 {ClipRect{.left = 10, .top = 0, .right = 11, .bottom = HEIGHT},
                                                  ClipRect{.left = 3, .top = 12, .right = 9, .bottom = 13}});
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto draw = [&](Presenter& presenter) {
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT},
                                      renderer, palette, effects);
            });
    };
    Presenter baseline = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const std::vector<std::uint8_t> expected = draw(baseline);
    const auto expected_format = wh::gpu::testing::PresenterAccess::mask_format(baseline);
    CAPTURE(static_cast<int>(expected_format));
    for (const SDL_GPUTextureFormat format :
         {SDL_GPU_TEXTUREFORMAT_R16_UINT, SDL_GPU_TEXTUREFORMAT_R32_UINT, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT}) {
        CAPTURE(static_cast<int>(format));
        if (!SDL_GPUTextureSupportsFormat(
                gpu.device.get(), format, SDL_GPU_TEXTURETYPE_2D,
                SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ)) {
            continue;
        }
        Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        wh::gpu::testing::PresenterAccess::force_mask_format(presenter, format);
        CHECK(draw(presenter) == expected);
        CHECK(wh::gpu::testing::PresenterAccess::mask_format(presenter) == format);
        CHECK_FALSE(presenter.global_illumination_fallback_reason());
        CHECK_FALSE(presenter.fallback_reason());
    }
}

TEST_CASE("global illumination skips a corner pixel at a short sky segment boundary on both sides", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SIDE = 24;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    SkyMap right_map = rc_sky_map(SIDE, SIDE);
    rc_map_fill(right_map, {.left = 16, .top = 8, .right = 17, .bottom = 9}, 1);
    SkyMap left_map = rc_sky_map(SIDE, SIDE);
    rc_map_fill(left_map, {.left = 7, .top = 8, .right = 8, .bottom = 9}, 1);
    const auto draw_with = [&](const SkyMap& map) {
        const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, SIDE, SIDE);
        const EffectInputs inputs = rc_sky_inputs(map, 0, 0);
        const FrameEffects effects = rc_effects(inputs, lighting);
        return rc_draw_view(gpu, presenter, renderer, palette, effects);
    };
    const std::vector<std::uint8_t> right = draw_with(right_map);
    const std::vector<std::uint8_t> left = draw_with(left_map);
    for (std::int32_t y = 0; y < SIDE; ++y) {
        for (std::int32_t x = 0; x < SIDE; ++x) {
            INFO("pixel " << x << ", " << y);
            CHECK(colour_in(right, SIDE, x, y) == colour_in(left, SIDE, (SIDE - 1) - x, y));
        }
    }
    CHECK(colour_in(right, SIDE, 12, 12).at(0) == 207);
    CHECK(colour_in(left, SIDE, 11, 12).at(0) == 207);
}

TEST_CASE("global illumination validates a cascade step cutting a picture corner", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 34;
    constexpr std::int32_t HEIGHT = 51;
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 1024};
    const EffectInputs inputs{.lights = {Light{.x = 0, .y = 0, .radius = 1}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer renderer =
        rc_blocks_scene(gpu, WIDTH, HEIGHT, {ClipRect{.left = 33, .top = 50, .right = 34, .bottom = 51}});
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    static_cast<void>(presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        }));

    // Row-major cascade 1 (5 by 7 probes, 32 rays, an atlas 1024 by 2 entries)
    // is in the ping-pong target's second tile. Probe (35.5, 43.5) is index
    // (4, 5), 29; its ray 9 begins outside the right edge and cuts corner pixel
    // (33, 50) between sample points.
    SDL_GPUTexture* raw = wh::gpu::testing::PresenterAccess::raw_cascade(presenter, 1);
    REQUIRE(raw != nullptr);
    constexpr std::int32_t ATLAS_WIDTH = 1024;
    constexpr std::int32_t ATLAS_HEIGHT = 2;
    const std::vector<std::uint8_t> entries = read_back(gpu, raw, ATLAS_WIDTH, ATLAS_HEIGHT, 8);
    constexpr std::int32_t PROBE_INDEX = (5 * 5) + 4;
    constexpr std::int32_t RAY = 9;
    const std::int32_t entry = (PROBE_INDEX * 32) + RAY;
    const std::size_t at = ((static_cast<std::size_t>(entry / ATLAS_WIDTH) * ATLAS_WIDTH) +
                            static_cast<std::size_t>(entry % ATLAS_WIDTH)) *
                           8;
    CHECK(entries.at(at + 6) == 0);
    CHECK(entries.at(at + 7) == 0);
}

TEST_CASE("global illumination off ignores the sky terrain mask byte for byte", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    SkyMap map = rc_sky_map(SCREEN_WIDTH, SCREEN_HEIGHT);
    rc_map_fill(map, {.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = 8}, 1);
    rc_map_fill(map, {.left = 0, .top = 16, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT}, 1);
    const GPURenderer renderer = rc_map_scene(gpu, map, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    IndexedSurface target(SCREEN_WIDTH, SCREEN_HEIGHT);
    LayerPlanes planes(SCREEN_WIDTH, SCREEN_HEIGHT);
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            const bool land = map.at(x, y) != 0;
            target.put_pixel(x, y, land ? 2 : 1);
            planes.wrote(x, y, land ? Layer::LAND : Layer::BACK);
        }
    }

    const EffectInputs with_sky = rc_sky_inputs(map, 0, 0);
    const EffectInputs no_sky;
    const Style style{.lighting = lighting};
    const RgbaImage expected = resolved(target, planes, palette, style, no_sky);
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw_off = [&](const EffectInputs& inputs) {
        const std::vector<std::uint8_t> shown =
            presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, WHOLE_SCREEN, renderer, palette,
                                      {.style = style, .inputs = &inputs});
            });
        return first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "";
    };
    CHECK(draw_off(with_sky));
    CHECK(draw_off(no_sky));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
}

TEST_CASE("global illumination allocation failures during resize keep the full-colour lighting path", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Lighting lighting{.ambient = {160, 160, 160}, .back_share = 128, .most = 512};
    const EffectInputs inputs{.lights = {Light{.x = 3, .y = 8, .radius = 8}}};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    const GPURenderer initial = rc_scene(gpu, SCREEN_WIDTH, SCREEN_HEIGHT);
    constexpr std::int32_t NEXT_WIDTH = 17;
    constexpr std::int32_t NEXT_HEIGHT = 11;
    const GPURenderer resized = rc_scene(gpu, NEXT_WIDTH, NEXT_HEIGHT);
    IndexedSurface target(NEXT_WIDTH, NEXT_HEIGHT);
    LayerPlanes planes(NEXT_WIDTH, NEXT_HEIGHT);
    rc_target(resized, target, planes);
    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = lighting}, inputs);
    const FrameEffects effects = rc_effects(inputs, lighting);
    for (const int allowed : {1}) {
        INFO("integer textures allowed before failure: " << allowed);
        Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
        const std::vector<std::uint8_t> first =
            presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, WHOLE_SCREEN, initial, palette, effects);
            });
        CHECK_FALSE(first.empty());
        CHECK_FALSE(presenter.global_illumination_fallback_reason());
        CHECK_FALSE(presenter.fallback_reason());

        wh::gpu::testing::PresenterAccess::refuse_picture_after(presenter, allowed);
        const std::vector<std::uint8_t> shown =
            presented(gpu, RC_SCREEN_FORMAT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, WHOLE_SCREEN, resized, palette, effects);
            });
        CHECK(first_difference(shown, expected_resolved_screen(expected, WHOLE_SCREEN), RC_SCREEN_FORMAT) == "");
        CHECK(presenter.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(presenter.fallback_reason());
    }
}

TEST_CASE("global illumination bloom normalizes two overbright particles to a known glow", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SIDE = 16;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE};
    const Lighting lighting{.ambient = {128, 128, 128}, .back_share = 256, .most = 768};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette{};
    GPURenderer renderer = must(GPURenderer::create(gpu.device, SIDE, SIDE));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = PLACE, .colour = 0});
    CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(scene_commands.get(), frame));
    must(scene_commands.submit());

    const Particle ember{.x = (8 * 16) + 8,
                         .y = (8 * 16) + 8,
                         .radius = 1,
                         .colour = {.red = 255, .green = 255, .blue = 255},
                         .strength = 256,
                         .blend = Blend::ADD};
    const EffectInputs inputs{.particles = {ember, ember}};
    Presenter presenter = must(Presenter::create(gpu.device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM));
    const auto draw = [&](std::optional<Bloom> bloom) {
        const FrameEffects effects{.style = Style{.particles = Particles{}, .bloom = bloom},
                                   .inputs = &inputs,
                                   .global_illumination = true,
                                   .global_lighting = lighting};
        return presented_of(gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SIDE, SIDE,
                            [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                return presenter.draw(commands, screen, PLACE, renderer, palette, effects);
                            });
    };
    const std::vector<std::uint8_t> plain = draw(std::nullopt);
    const std::vector<std::uint8_t> bloomed = draw(Bloom{.threshold = 200, .cell = 1, .radius = 1, .strength = 256});
    CHECK(colour_in(plain, SIDE, 9, 8).at(0) == 0);
    CHECK(colour_in(bloomed, SIDE, 9, 8).at(0) == 63);
    CHECK(colour_in(bloomed, SIDE, 8, 9).at(0) == 63);
    CHECK(colour_in(bloomed, SIDE, 9, 9).at(0) == 31);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination mirrors roofs on a vertical sky-cell boundary", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 8;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto shown_for = [&](std::int32_t height, ClipRect floor, ClipRect roof, std::int32_t roof_x) {
        ClipRect placed_roof = roof;
        placed_roof.left = roof_x;
        placed_roof.right = roof_x + 1;
        const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, height, {floor, placed_roof});
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, height, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = height},
                                      renderer, palette, effects);
            });
    };
    const auto mirrored = [&](const std::vector<std::uint8_t>& left, const std::vector<std::uint8_t>& right,
                              std::int32_t height) {
        bool same = left.size() == right.size();
        for (std::int32_t y = 0; y < height && same; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                for (std::int32_t channel = 0; channel < CHANNELS; ++channel) {
                    const std::size_t a =
                        (((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x)) * CHANNELS) +
                        static_cast<std::size_t>(channel);
                    const std::size_t b =
                        (((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>((WIDTH - 1) - x)) *
                         CHANNELS) +
                        static_cast<std::size_t>(channel);
                    same = same && left.at(a) == right.at(b);
                }
            }
        }
        return same;
    };

    const ClipRect tall_floor{.left = 0, .top = 8, .right = WIDTH, .bottom = 16};
    const ClipRect tall_roof{.left = 0, .top = 0, .right = 1, .bottom = 1};
    const std::vector<std::uint8_t> tall_left = shown_for(16, tall_floor, tall_roof, 3);
    const std::vector<std::uint8_t> tall_right = shown_for(16, tall_floor, tall_roof, 4);
    CHECK(mirrored(tall_left, tall_right, 16));

    const ClipRect deep_floor{.left = 0, .top = 40, .right = WIDTH, .bottom = 48};
    const ClipRect deep_roof{.left = 0, .top = 32, .right = 1, .bottom = 33};
    const std::vector<std::uint8_t> deep_left = shown_for(48, deep_floor, deep_roof, 3);
    const std::vector<std::uint8_t> deep_right = shown_for(48, deep_floor, deep_roof, 4);
    CHECK(mirrored(deep_left, deep_right, 48));
    CHECK(colour_in(deep_left, WIDTH, 0, 40) == colour_in(deep_right, WIDTH, WIDTH - 1, 40));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination fixes its light ceiling at 768 for either ordinary lighting most", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 24;
    constexpr std::int32_t HEIGHT = 17;
    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
    const Lighting low{.ambient = {208, 208, 208}, .back_share = 256, .most = 512};
    const Lighting high{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    std::vector<Light> lights(
        64, Light{.x = 12, .y = 9, .radius = 8, .colour = {.red = 255, .green = 255, .blue = 255}, .strength = 256});
    const EffectInputs inputs{.lights = std::move(lights)};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = PLACE, .colour = 2});
    CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(scene_commands.get(), frame));
    must(scene_commands.submit());
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const auto draw = [&](const Lighting& lighting) {
        const FrameEffects effects = rc_effects(inputs, lighting);
        return presented_of(gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT,
                            [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                                return presenter.draw(commands, screen, PLACE, renderer, palette, effects);
                            });
    };
    const std::vector<std::uint8_t> low_frame = draw(low);
    const std::vector<std::uint8_t> high_frame = draw(high);
    CHECK(colour_in(low_frame, WIDTH, 12, 9).at(0) == 192);
    CHECK(colour_in(high_frame, WIDTH, 12, 9).at(0) == 192);
    CHECK(low_frame == high_frame);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination starts each sky ray's exemption in its entered cell", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 8;
    constexpr std::int32_t HEIGHT = 13;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const auto shown_for = [&](ClipRect first_caster, ClipRect second_caster) {
        const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT, {first_caster, second_caster});
        return presented_of(
            gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT},
                                      renderer, palette, effects);
            });
    };
    const std::vector<std::uint8_t> left = shown_for(ClipRect{.left = 1, .top = 9, .right = 2, .bottom = 10},
                                                     ClipRect{.left = 2, .top = 8, .right = 3, .bottom = 9});
    const std::vector<std::uint8_t> right = shown_for(ClipRect{.left = 6, .top = 9, .right = 7, .bottom = 10},
                                                      ClipRect{.left = 5, .top = 8, .right = 6, .bottom = 9});
    bool mirrored = left.size() == right.size();
    for (std::int32_t y = 0; y < HEIGHT && mirrored; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            mirrored = mirrored && colour_in(left, WIDTH, x, y) == colour_in(right, WIDTH, (WIDTH - 1) - x, y);
        }
    }
    CHECK(mirrored);
    CHECK(static_cast<int>(colour_in(left, WIDTH, 0, 9).at(0)) == 202);
    CHECK(static_cast<int>(colour_in(right, WIDTH, 7, 9).at(0)) == 202);
    CHECK(static_cast<int>(colour_in(left, WIDTH, 2, 8).at(0)) == 46);
    CHECK(static_cast<int>(colour_in(right, WIDTH, 5, 8).at(0)) == 46);
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}

TEST_CASE("global illumination mirrors corner-tied sky rays far across a wide picture", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 2056;
    constexpr std::int32_t HEIGHT = 16;
    const Lighting lighting{.ambient = {208, 208, 208}, .back_share = 256, .most = 1024};
    const EffectInputs inputs;
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = rc_palette();
    Presenter presenter = must(Presenter::create(gpu.device, RC_SCREEN_FORMAT));
    const FrameEffects effects = rc_effects(inputs, lighting);
    const GPURenderer renderer = rc_blocks_scene(gpu, WIDTH, HEIGHT,
                                                 {ClipRect{.left = 4, .top = 10, .right = 5, .bottom = 11},
                                                  ClipRect{.left = 2051, .top = 10, .right = 2052, .bottom = 11}});
    const std::vector<std::uint8_t> shown = presented_of(
        gpu, RC_SCREEN_FORMAT, WIDTH, HEIGHT, [&](const CommandBuffer& commands, const SwapchainTexture& screen) {
            return presenter.draw(commands, screen, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, renderer,
                                  palette, effects);
        });
    CHECK(colour_in(shown, WIDTH, 4, 10) == colour_in(shown, WIDTH, 2051, 10));
    CHECK(colour_in(shown, WIDTH, 4, 9) == colour_in(shown, WIDTH, 2051, 9));
    CHECK_FALSE(presenter.global_illumination_fallback_reason());
    CHECK_FALSE(presenter.fallback_reason());
}
