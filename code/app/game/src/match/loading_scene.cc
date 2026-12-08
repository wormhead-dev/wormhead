// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/loading_scene.hh>

#include <world/world_raster.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/loading_art.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <spdlog/spdlog.h>

#include <format>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace wh::game {

namespace {

using math::Fixed;

// The match's art comes from Gfx0.dir (ArtFiles), and so does its icon.
constexpr match_setup::GfxArchive ARCHIVE = match_setup::GfxArchive::GFX0;

// The scene's calls name no picture.
class NoPictures final : public renderer::ImageSource {
public:
    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId /*image*/) const override {
        return std::nullopt;
    }
};

}  // namespace

struct LoadingScene::Parts {
    Parts(renderer::LoadingArt&& loading_art, DrawBackend backend, std::int32_t picture_width,
          std::int32_t picture_height)
        : art(std::move(loading_art))
        , raster(backend, picture_width, picture_height)
        , driver(raster, *art.sprites, pictures)
        , width(picture_width)
        , height(picture_height) {}

    // The display points at the art and the raster.
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
    Parts(Parts&&) = delete;
    Parts& operator=(Parts&&) = delete;
    ~Parts() = default;

    void draw(const renderer::driver::Call& call) {
        if (const auto done = driver.draw(call); !done && !std::exchange(warned, true)) {
            spdlog::warn("the display doesn't draw the loading screen (display error {})",
                         std::to_underlying(done.error()));
        }
    }

    renderer::LoadingArt art;
    NoPictures pictures;
    WorldRaster raster;
    renderer::DisplayDriver driver;
    std::int32_t width;
    std::int32_t height;
    std::optional<std::int32_t> phase;
    std::uint32_t frame_toggle = 0;
    // A draw the display refuses is warned of once.
    bool warned = false;
};

LoadingScene::LoadingScene(std::unique_ptr<Parts> parts) : parts_(std::move(parts)) {}

LoadingScene::LoadingScene(LoadingScene&&) noexcept = default;
LoadingScene& LoadingScene::operator=(LoadingScene&&) noexcept = default;
LoadingScene::~LoadingScene() = default;

std::expected<LoadingScene, std::string> LoadingScene::load(const filesystem::GameFolder& folder, std::int32_t width,
                                                            std::int32_t height, DrawBackend backend) {
    const std::string_view gfx_path = match_setup::gfx_archive_path(ARCHIVE);
    const auto gfx = match_setup::open_archive(folder, gfx_path);
    if (!gfx) {
        return std::unexpected(std::format("{} doesn't open", gfx_path));
    }

    auto art = renderer::build_loading_art(*gfx);
    if (!art) {
        return std::unexpected(std::format("cdrom.spr in {} doesn't read", gfx_path));
    }

    return LoadingScene(std::make_unique<Parts>(std::move(*art), backend, width, height));
}

void LoadingScene::show_phase(std::int32_t phase) { parts_->phase = phase; }

MenuFrame LoadingScene::frame() {
    Parts& parts = *parts_;
    parts.frame_toggle ^= 1U;
    parts.driver.set_frame_toggle(parts.frame_toggle);
    parts.driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), Fixed::from_int(parts.width),
                               Fixed::from_int(parts.height));
    parts.driver.set_view_centre(Fixed::from_int(parts.width / 2), Fixed::from_int(parts.height / 2));

    // Black until the first step published; the bar's clear and icon after.
    const auto calls = renderer::loading_screen_calls(parts.width, parts.height, parts.phase.value_or(0));
    parts.draw(calls[0]);
    if (parts.phase) {
        parts.draw(calls[1]);
    }

    return {.drawn = parts.raster.take(), .palette = parts.art.palette};
}

void LoadingScene::resize(std::int32_t width, std::int32_t height) {
    parts_->width = width;
    parts_->height = height;
    parts_->raster.reset(parts_->raster.backend(), width, height);
}

void LoadingScene::set_backend(DrawBackend backend) {
    if (backend != parts_->raster.backend()) {
        parts_->raster.reset(backend, parts_->width, parts_->height);
    }
}

DrawBackend LoadingScene::backend() const { return parts_->raster.backend(); }

}  // namespace wh::game
