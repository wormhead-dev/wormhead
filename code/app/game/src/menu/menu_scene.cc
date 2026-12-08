// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/menu/menu_scene.hh>

#include <menu/menu_clouds.hh>
#include <world/world_raster.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/match_sprites.hh>
#include <wh/renderer/art/palette_slots.hh>
#include <wh/renderer/art/sky_gradient.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/driver/sprite_set.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/effects/drifters.hh>
#include <wh/renderer/match_view/world/drawn_kinds_binding.hh>
#include <wh/renderer/match_view/world/landscape_draw.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/renderer/resolve/drain.hh>
#include <wh/renderer/resolve/driver_call.hh>
#include <wh/sim/state/decor.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

using math::Fixed;

// The sprites come from Gfx0.dir, as a match WA shows in its standard
// colours, and the sky from the -Beach theme.
constexpr match_setup::GfxArchive ARCHIVE = match_setup::GfxArchive::GFX0;
constexpr std::string_view THEME_LEVEL = "DATA\\Level\\-Beach\\Level.dir";
// A numbered archive's banks are the same at every logic version.
constexpr bool NUMBERED_ARCHIVE = true;
constexpr std::int32_t ANY_LOGIC_VERSION = 0;

// The decor is drawn only at the highest detail, and the sky's parallax is
// on.
constexpr std::int32_t DETAIL = 5;
constexpr bool SKY_FIXED = false;
// The one picture the scene's records name.
constexpr renderer::ImageId SKY_PICTURE{1};

// The camera puts the clouds' band an eighth of the way down the picture.
constexpr std::int32_t BAND_PLACE_PARTS = 8;

constexpr std::int32_t BLACK = 0;

// The gradient, the only picture the records name.
class SkyPicture final : public renderer::ImageSource {
public:
    explicit SkyPicture(assets::Image sky) : sky_(std::move(sky)) {}

    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId image) const override {
        if (image != SKY_PICTURE) {
            return std::nullopt;
        }

        return renderer::view_of(sky_);
    }

    // The gradient's first colour, top left.
    [[nodiscard]] std::int32_t top_colour() const { return sky_.pixel(0, 0); }

private:
    assets::Image sky_;
};

// The art the scene is drawn with, in WA's palette indices.
struct SceneArt {
    renderer::SpriteBanks banks;
    std::unique_ptr<renderer::SpriteSet> sprites;
    renderer::Palette palette{};
};

// What the folder gives the scene: its art, and the sky's picture.
struct SceneFiles {
    SceneArt art;
    assets::Image sky;
};

// The Gfx sprite table's entry for `sprite`.
std::optional<assets::SpriteTableEntry> table_entry(std::uint16_t sprite) {
    const auto entries = assets::gfx_sprites();
    const auto found = std::ranges::find(entries, sprite, &assets::SpriteTableEntry::id);
    if (found == entries.end()) {
        return std::nullopt;
    }

    return *found;
}

// The clouds' sprites, registered as the Gfx sprite table registers them.
std::expected<void, std::string> register_clouds(renderer::SpriteSet& sprites, const MenuClouds& clouds,
                                                 const assets::DirArchive& gfx, std::string_view gfx_path,
                                                 assets::PaletteRegistry& bank) {
    for (const std::uint16_t sprite : clouds.sprites()) {
        const auto entry = table_entry(sprite);
        if (!entry) {
            return std::unexpected(std::format("the Gfx sprite table has no sprite {}", sprite));
        }

        if (!renderer::register_sprite_table(sprites, std::span(&*entry, 1), gfx, bank)) {
            return std::unexpected(std::format("{} in {} doesn't read", entry->file, gfx_path));
        }

        if (sprites.kind(sprite) != renderer::SpriteKind::STATIC) {
            return std::unexpected(std::format("{} has no {}", gfx_path, entry->file));
        }
    }

    return {};
}

std::expected<SceneFiles, std::string> load_files(const filesystem::GameFolder& folder, const MenuClouds& clouds) {
    const std::string_view gfx_path = match_setup::gfx_archive_path(ARCHIVE);
    const auto gfx = match_setup::open_archive(folder, gfx_path);
    if (!gfx) {
        return std::unexpected(std::format("{} doesn't open", gfx_path));
    }

    const auto level = match_setup::open_archive(folder, THEME_LEVEL);
    if (!level) {
        return std::unexpected(std::format("{} doesn't open", THEME_LEVEL));
    }

    renderer::PaletteSlots slots;
    auto banks = renderer::create_sprite_banks(slots, NUMBERED_ARCHIVE, ANY_LOGIC_VERSION);
    if (!banks) {
        return std::unexpected("the palette has no room for the banks");
    }

    auto sprites = std::make_unique<renderer::SpriteSet>();
    if (auto registered = register_clouds(*sprites, clouds, *gfx, gfx_path, banks->sprites); !registered) {
        return std::unexpected(std::move(registered.error()));
    }

    renderer::SkyGradient sky = renderer::build_sky_gradient(&*level, banks->landscape, banks->landscape.added().size(),
                                                             renderer::STOCK_MAP_HEIGHT);
    if (!sky.picture) {
        return std::unexpected(std::format("{} has no gradient.img that reads", THEME_LEVEL));
    }

    renderer::Palette palette{};

    for (const assets::PaletteRegistry* bank : {&banks->sprites, &banks->water, &banks->landscape}) {
        renderer::set_palette(palette, *bank, renderer::bank_colours(*bank));
    }

    return SceneFiles{.art = {.banks = *banks, .sprites = std::move(sprites), .palette = palette},
                      .sky = std::move(*sky.picture)};
}

}  // namespace

struct MenuScene::Parts {
    Parts(SceneArt&& files_art, assets::Image&& sky_picture, MenuClouds&& scattered, std::int32_t picture_width,
          std::int32_t picture_height)
        : art(std::move(files_art))
        , sky(std::move(sky_picture))
        , raster(DrawBackend::SDL, picture_width, picture_height)
        , driver(raster, *art.sprites, sky)
        , clouds(std::move(scattered))
        , width(picture_width)
        , height(picture_height) {}

    // The display points at the art, the sky and the raster.
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
    Parts(Parts&&) = delete;
    Parts& operator=(Parts&&) = delete;
    ~Parts() = default;

    void draw(const renderer::driver::Call& call) {
        if (const auto done = driver.draw(call); !done && !std::exchange(warned_display, true)) {
            spdlog::warn("the display doesn't draw a part of the menu's sky (display error {})",
                         std::to_underlying(done.error()));
        }
    }

    // The sky's records and each cloud's, as a match pushes them.
    [[nodiscard]] renderer::DrawList records() const {
        renderer::DrawList list;
        renderer::match_view::push_sky_gradient(SKY_PICTURE, sky.top_colour(), SKY_FIXED, list);

        for (const sim::DecorBlock& cloud : clouds.blocks()) {
            sim::Decor decor{};
            decor.block = cloud;
            renderer::match_view::draw_decor(renderer::match_view::decor_sprite(decor), clock.toward_next(), DETAIL,
                                             list);
        }

        return list;
    }

    // The camera over the picture's middle across, and down where the
    // clouds' band is an eighth of the way down the picture.
    [[nodiscard]] renderer::Camera camera() const {
        const Fixed x = Fixed::from_int(width / 2);
        const Fixed y = Fixed::from_int(clouds.band_top() + (height / 2) - (height / BAND_PLACE_PARTS));
        return {.x = x, .y = y, .anchor_x = x, .anchor_y = y};
    }

    SceneArt art;
    SkyPicture sky;
    WorldRaster raster;
    renderer::DisplayDriver driver;
    MenuClouds clouds;
    FrameClock clock;
    std::int32_t width;
    std::int32_t height;
    std::uint32_t frame_toggle = 0;
    // Each fault is warned of once: the picture's fill, a draw the display
    // refuses, and a list that doesn't drain.
    bool warned_fill = false;
    bool warned_display = false;
    bool warned_drain = false;
};

MenuScene::MenuScene(std::unique_ptr<Parts> parts) : parts_(std::move(parts)) {}

MenuScene::MenuScene(MenuScene&&) noexcept = default;
MenuScene& MenuScene::operator=(MenuScene&&) noexcept = default;
MenuScene::~MenuScene() = default;

std::expected<MenuScene, std::string> MenuScene::load(const filesystem::GameFolder& folder, std::int32_t width,
                                                      std::int32_t height) {
    MenuClouds clouds(width);
    auto files = load_files(folder, clouds);
    if (!files) {
        return std::unexpected(std::move(files.error()));
    }

    return MenuScene(
        std::make_unique<Parts>(std::move(files->art), std::move(files->sky), std::move(clouds), width, height));
}

void MenuScene::advance(std::uint64_t now_ms) {
    const std::size_t due = parts_->clock.advance(now_ms);

    for (std::size_t step = 0; step < due; ++step) {
        parts_->clouds.step();
    }
}

MenuFrame MenuScene::frame() {
    Parts& parts = *parts_;
    parts.frame_toggle ^= 1U;
    parts.driver.set_frame_toggle(parts.frame_toggle);

    const Fixed right = Fixed::from_int(parts.width);
    const Fixed bottom = Fixed::from_int(parts.height);
    parts.driver.set_view_centre(Fixed::from_int(0), Fixed::from_int(0));
    parts.driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), right, bottom);

    // The picture starts black, as a match's.
    if (const auto filled = parts.driver.draw(renderer::driver::FillRect{
            .left = 0, .top = 0, .right = parts.width, .bottom = parts.height, .colour = BLACK});
        !filled && !std::exchange(parts.warned_fill, true)) {
        spdlog::warn("the display doesn't fill the menu's sky black (display error {})",
                     std::to_underlying(filled.error()));
    }

    parts.driver.set_view_centre(Fixed::from_int(parts.width / 2), Fixed::from_int(parts.height / 2));

    if (const auto calls = renderer::drain(parts.records(), parts.camera())) {
        for (const renderer::driver::Call& call : *calls) {
            parts.draw(call);
        }
    } else if (!std::exchange(parts.warned_drain, true)) {
        spdlog::warn("the menu's sky doesn't drain: its picture is left black");
    }

    return {.drawn = parts.raster.take(), .palette = parts.art.palette};
}

void MenuScene::resize(std::int32_t width, std::int32_t height) {
    parts_->width = width;
    parts_->height = height;
    parts_->clouds.resize(width);
    parts_->raster.reset(parts_->raster.backend(), width, height);
}

DrawBackend MenuScene::backend() const { return parts_->raster.backend(); }

void MenuScene::set_backend(DrawBackend backend) {
    if (backend != parts_->raster.backend()) {
        parts_->raster.reset(backend, parts_->width, parts_->height);
    }
}

}  // namespace wh::game
