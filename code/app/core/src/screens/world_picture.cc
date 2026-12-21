// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/world_picture.hh>

#include <wh/game/world/draw_backend.hh>
#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <expected>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

namespace {

std::string_view name_of(game::DrawBackend backend) { return backend == game::DrawBackend::CPU ? "the CPU" : "SDL"; }

}  // namespace

WorldPicture::WorldPicture(Target&& target, gpu::Presenter&& presenter)
    : target_(std::move(target))
    , presenter_(std::move(presenter)) {}

std::expected<WorldPicture, std::string> WorldPicture::create(const sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                              const sdl::PixelSize& size, game::DrawBackend backend,
                                                              std::optional<std::uint8_t> clear) {
    auto target = make_target(device, backend, size);
    if (!target) {
        return std::unexpected(std::move(target.error()));
    }

    auto presenter = gpu::Presenter::create(device, format, clear);
    if (!presenter) {
        return std::unexpected(std::move(presenter.error()));
    }

    return WorldPicture(std::move(*target), std::move(*presenter));
}

std::expected<WorldPicture::Target, std::string> WorldPicture::make_target(const sdl::GpuDevice& device,
                                                                           game::DrawBackend backend,
                                                                           const sdl::PixelSize& size) {
    if (backend == game::DrawBackend::CPU) {
        auto picture = gpu::CPUPicture::create(device, size.width, size.height);
        if (!picture) {
            return std::unexpected(std::move(picture.error()));
        }

        return Target(std::move(*picture));
    }

    auto renderer = gpu::GPURenderer::create(device, size.width, size.height);
    if (!renderer) {
        return std::unexpected(std::move(renderer.error()));
    }

    return Target(std::move(*renderer));
}

game::DrawBackend WorldPicture::backend() const {
    return std::holds_alternative<gpu::CPUPicture>(target_) ? game::DrawBackend::CPU : game::DrawBackend::SDL;
}

std::int32_t WorldPicture::width() const {
    return std::visit([](const auto& target) { return target.width(); }, target_);
}

std::int32_t WorldPicture::height() const {
    return std::visit([](const auto& target) { return target.height(); }, target_);
}

bool WorldPicture::use(const sdl::GpuDevice& device, game::DrawBackend backend, std::string_view world) {
    return use_all(device, backend, {this}, world);
}

bool WorldPicture::use_all(const sdl::GpuDevice& device, game::DrawBackend backend,
                           std::initializer_list<WorldPicture*> pictures, std::string_view world) {
    // Each target is made before any is taken, so a refused one leaves none
    // of the pictures switched.
    std::vector<std::pair<WorldPicture*, Target>> made;
    for (WorldPicture* picture : pictures) {
        if (backend == picture->backend()) {
            continue;
        }

        auto target = make_target(device, backend, {.width = picture->width(), .height = picture->height()});
        if (!target) {
            spdlog::warn("{} isn't drawn by {}, so it stays drawn by {}: {}", world, name_of(backend),
                         name_of(picture->backend()), target.error());
            return false;
        }

        made.emplace_back(picture, std::move(*target));
    }

    for (auto& [picture, target] : made) {
        picture->target_ = std::move(target);
    }

    if (!made.empty()) {
        spdlog::debug("{} drawn by {}", world, name_of(backend));
    }

    return true;
}

bool WorldPicture::fit(const sdl::GpuDevice& device, const sdl::PixelSize& size, std::string_view world) {
    const bool same = size.width == width() && size.height == height();
    const bool refused = refused_ && refused_->width == size.width && refused_->height == size.height;
    if (same || refused) {
        return false;
    }

    auto target = make_target(device, backend(), size);
    if (!target) {
        spdlog::warn("{} isn't drawn at {} by {}, so it stays at {} by {}: {}", world, size.width, size.height, width(),
                     height(), target.error());
        refused_ = size;
        return false;
    }

    target_ = std::move(*target);
    refused_.reset();
    return true;
}

void WorldPicture::resize(const sdl::GpuDevice& device, const sdl::PixelSize& size, std::string_view world) {
    const bool refused = refused_ && refused_->width == size.width && refused_->height == size.height;
    if (refused) {
        return;
    }

    if (auto resized = resized_target(device, size); !resized) {
        spdlog::warn("{} isn't drawn at {} by {}, so it stays at {} by {}: {}", world, size.width, size.height, width(),
                     height(), resized.error());
        refused_ = size;
        return;
    }

    refused_.reset();
}

std::expected<void, std::string> WorldPicture::resized_target(const sdl::GpuDevice& device,
                                                              const sdl::PixelSize& size) {
    if (auto* renderer = std::get_if<gpu::GPURenderer>(&target_)) {
        return renderer->resize(device, size.width, size.height);
    }

    if (size.width == width() && size.height == height()) {
        return {};
    }

    auto target = make_target(device, game::DrawBackend::CPU, size);
    if (!target) {
        return std::unexpected(std::move(target.error()));
    }

    target_ = std::move(*target);
    return {};
}

std::expected<void, std::string> WorldPicture::draw(const sdl::CommandBuffer& commands,
                                                    const sdl::SwapchainTexture& screen,
                                                    const renderer::ClipRect& place, const game::WorldPixels& drawn,
                                                    const renderer::Palette& palette, const WorldEffects& effects) {
    if (const auto* ops = std::get_if<renderer::gpu::FrameOps>(&drawn)) {
        auto* renderer = std::get_if<gpu::GPURenderer>(&target_);
        if (renderer == nullptr) {
            return std::unexpected("the GPU's frame isn't for a picture the CPU's frames are copied into");
        }

        if (auto done = renderer->draw(commands.get(), *ops, effects.layers); !done) {
            return std::unexpected(std::move(done.error()));
        }

        renderer::gpu::Style style{.drop_shadow = effects.shadow,
                                   .lighting = effects.lighting,
                                   .particles = effects.particles,
                                   .bloom = effects.bloom};
        if (effects.global_illumination) {
            style.lighting = std::nullopt;
        }

        const gpu::FrameEffects frame_effects{.style = style,
                                              .inputs = effects.inputs,
                                              .global_illumination = effects.global_illumination,
                                              .global_lighting = effects.lighting.value_or(renderer::gpu::Lighting{})};
        auto result = presenter_.draw(commands.get(), screen, place, *renderer, palette, frame_effects);
        if (effects.global_illumination && !warned_global_illumination_) {
            if (const std::optional<std::string>& reason = presenter_.global_illumination_fallback_reason()) {
                spdlog::warn("global illumination is off: {}", *reason);
                warned_global_illumination_ = true;
            }
        }

        return result;
    }

    auto* picture = std::get_if<gpu::CPUPicture>(&target_);
    if (picture == nullptr) {
        return std::unexpected("the CPU's frame isn't for a picture the GPU draws into");
    }

    const renderer::IndexedSurface& pixels = std::get<std::reference_wrapper<const renderer::IndexedSurface>>(drawn);
    if (auto copied = picture->upload(commands.get(), pixels); !copied) {
        return std::unexpected(std::move(copied.error()));
    }

    return presenter_.draw(commands.get(), screen, place, *picture, palette);
}

}  // namespace wh::app
