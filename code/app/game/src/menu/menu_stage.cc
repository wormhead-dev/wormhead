// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/menu/menu_stage.hh>

#include <menu/stage_art.hh>
#include <menu/stage_worm.hh>
#include <world/world_raster.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/math/fixed.hh>
#include <wh/math/random.hh>
#include <wh/renderer/art/match_sprites.hh>
#include <wh/renderer/art/palette_slots.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/driver/sprite_set.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

using ids::Sprite;
using math::Fixed;

// The sprites come from Gfx0.dir, as a match WA shows in its standard
// colours.
constexpr match_setup::GfxArchive ARCHIVE = match_setup::GfxArchive::GFX0;
// A numbered archive's banks are the same at every logic version.
constexpr bool NUMBERED_ARCHIVE = true;
constexpr std::int32_t ANY_LOGIC_VERSION = 0;
// The one picture the stage's calls name.
constexpr renderer::ImageId ISLAND_PICTURE{1};
// The theme the island is cut from: turf over rock.
constexpr std::string_view THEME_LEVEL = "DATA\\Level\\-Farm\\Level.dir";

// The ground is about this many rows down the picture: over it a worm at
// its highest, in the last of a jump for joy.
constexpr std::int32_t GROUND = 46;
// The display centres a sprite on its place. A worm's body is a column
// right of its sprite's middle, and its tail ends 13 rows under it; a
// grave stands about its sprite's middle, 3 rows under it.
constexpr std::int32_t WORM_LEFT_OF_BODY = 1;
constexpr std::int32_t WORM_OVER_FOOT = 13;
constexpr std::int32_t GRAVE_OVER_FOOT = 3;
// Each stands a row into the turf.
constexpr std::int32_t SUNK = 1;
// The grave's column and the worm's, either side of the island's middle.
constexpr std::int32_t GRAVE_X = 38;
constexpr std::int32_t WORM_X = 76;
// The generator's low bits come round soonest, so the grave is picked by a
// number's high ones.
constexpr std::uint32_t PICK_SHIFT = 16;

// The bazooka drawn stays out a second and a half.
constexpr std::int32_t HELD_STEPS = 75;
// The bazooka's aim that points level.
constexpr std::size_t LEVEL_AIM = 16;
constexpr std::size_t RADIO_CALLS = 3;
constexpr std::size_t SALUTES = 2;
constexpr std::size_t JUMPS = 4;

constexpr std::array GRAVES{Sprite::GRAVE1, Sprite::GRAVE2, Sprite::GRAVE3,
                            Sprite::GRAVE4, Sprite::GRAVE5, Sprite::GRAVE6};

// Every sprite the worm may show; the first is the one the stage can't do
// without.
constexpr std::array WORM_SPRITES{Sprite::WBRTH1,  Sprite::WBLINK1,  Sprite::WBLINK2, Sprite::WGLNCE1, Sprite::WGLNCE2,
                                  Sprite::WOLOOK,  Sprite::WULOOK,   Sprite::WPEEK,   Sprite::WSCRTCH, Sprite::WLAZY,
                                  Sprite::WSKIPGO, Sprite::WBACKFLP, Sprite::WBAZLNK, Sprite::WBAZ,    Sprite::WAIRLNK,
                                  Sprite::WAIRTLK, Sprite::WSELECT,  Sprite::WWINNER};

std::vector<StageMove> times(Sprite sprite, std::size_t count) {
    return std::vector(count, StageMove{.sprite = sprite, .play = StagePlay::FORWARD});
}

// Out with `draw`, the `held` moves, and away again.
std::vector<StageMove> draw_and_hold(Sprite draw, std::vector<StageMove>&& held) {
    std::vector<StageMove> moves = std::move(held);
    moves.insert(moves.begin(), StageMove{.sprite = draw, .play = StagePlay::FORWARD});
    moves.push_back({.sprite = draw, .play = StagePlay::BACKWARD});
    return moves;
}

// What the worm does about `mood`.
std::vector<StageMove> moves_for(StageMood mood) {
    switch (mood) {
    case StageMood::LOCAL:
        return draw_and_hold(
            Sprite::WBAZLNK,
            {{.sprite = Sprite::WBAZ, .play = StagePlay::HOLD, .frame = LEVEL_AIM, .steps = HELD_STEPS}});
    case StageMood::WORMNET:
        return draw_and_hold(Sprite::WAIRLNK, times(Sprite::WAIRTLK, RADIO_CALLS));
    case StageMood::STEAM:
        return {{.sprite = Sprite::WPEEK, .play = StagePlay::THERE_AND_BACK},
                {.sprite = Sprite::WOLOOK, .play = StagePlay::THERE_AND_BACK}};
    case StageMood::TEAMS:
        return times(Sprite::WSELECT, SALUTES);
    case StageMood::PLAY:
        return times(Sprite::WWINNER, JUMPS);
    case StageMood::NONE:
        break;
    }

    return {};
}

// The Gfx sprite table's entry for `sprite`.
std::optional<assets::SpriteTableEntry> table_entry(Sprite sprite) {
    const auto entries = assets::gfx_sprites();
    const auto found = std::ranges::find(entries, std::to_underlying(sprite), &assets::SpriteTableEntry::id);
    if (found == entries.end()) {
        return std::nullopt;
    }

    return *found;
}

// What the folder gives the stage: its sprites, registered as the Gfx
// sprite table registers them, how each plays, its island, and the colours
// of both.
struct StageArt {
    std::unique_ptr<renderer::SpriteSet> drawn;
    StageSprites sprites;
    StageIsland island;
    renderer::Palette palette{};
};

// One of the graves `sprites` holds, by `number`; none when it holds none.
std::optional<Sprite> picked_grave(const StageSprites& sprites, std::uint32_t number) {
    std::vector<Sprite> held;
    held.reserve(GRAVES.size());
    for (const Sprite sprite : GRAVES) {
        if (sprites.contains(sprite)) {
            held.push_back(sprite);
        }
    }

    if (held.empty()) {
        return std::nullopt;
    }

    return held[(number >> PICK_SHIFT) % held.size()];
}

}  // namespace

struct MenuStage::Parts {
    // `number` picks the grave, and the worm's generator goes on from it, so
    // the grave tells nothing of when the worm fidgets.
    Parts(StageArt&& files_art, std::uint32_t number)
        : art(std::move(files_art))
        , pictures{{ISLAND_PICTURE, art.island.picture}}
        , raster(DrawBackend::SDL, WIDTH, HEIGHT)
        , driver(raster, *art.drawn, pictures)
        , grave(picked_grave(art.sprites, number))
        , worm(number) {
        step();
    }

    // The display points at the art, the pictures and the raster.
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
    Parts(Parts&&) = delete;
    Parts& operator=(Parts&&) = delete;
    ~Parts() = default;

    StageArt art;
    renderer::ImageSet pictures;
    WorldRaster raster;
    renderer::DisplayDriver driver;
    // None when the game has no grave's sprite.
    std::optional<Sprite> grave;
    StageWorm worm;
    FrameClock clock;
    StageMood mood = StageMood::NONE;
    // A draw the display refuses is warned of once.
    bool warned_display = false;

    [[nodiscard]] std::int32_t ground_at(std::int32_t x) const {
        return art.island.ground[static_cast<std::size_t>(std::clamp(x, 0, WIDTH - 1))];
    }

    void step() { worm.step(art.sprites); }

    void draw(const renderer::driver::Call& call) {
        if (const auto done = driver.draw(call); !done && !std::exchange(warned_display, true)) {
            spdlog::warn("the display doesn't draw a part of the menu's stage (display error {})",
                         std::to_underlying(done.error()));
        }
    }

    // `frame` of `sprite` centred on (`x`, `y`); a sprite the stage hasn't
    // isn't drawn.
    void draw_sprite(Sprite sprite, std::size_t frame, std::int32_t x, std::int32_t y) {
        const auto known = art.sprites.find(sprite);
        if (known == art.sprites.end()) {
            return;
        }

        draw(renderer::driver::DrawSprite{.x = Fixed::from_int(x),
                                          .y = Fixed::from_int(y),
                                          .sprite = std::to_underlying(sprite),
                                          .phase = stage_phase(known->second, frame)});
    }
};

MenuStage::MenuStage(std::unique_ptr<Parts> parts) : parts_(std::move(parts)) {}

MenuStage::MenuStage(MenuStage&&) noexcept = default;

MenuStage& MenuStage::operator=(MenuStage&&) noexcept = default;

MenuStage::~MenuStage() = default;

std::expected<MenuStage, std::string> MenuStage::load(const filesystem::GameFolder& folder, std::uint32_t seed) {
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

    StageArt art{.drawn = std::make_unique<renderer::SpriteSet>(), .sprites = {}, .island = {}};
    for (const std::span<const Sprite> wanted :
         {std::span<const Sprite>(WORM_SPRITES), std::span<const Sprite>(GRAVES)}) {
        for (const Sprite sprite : wanted) {
            const auto entry = table_entry(sprite);
            const auto plays = stage_sprite(*gfx, sprite);
            if (!entry || !plays ||
                !renderer::register_sprite_table(*art.drawn, std::span(&*entry, 1), *gfx, banks->sprites)) {
                continue;
            }

            if (art.drawn->kind(std::to_underlying(sprite)) == renderer::SpriteKind::STATIC) {
                art.sprites.emplace(sprite, *plays);
            }
        }
    }

    if (!art.sprites.contains(WORM_SPRITES.front())) {
        return std::unexpected(std::format("{} has no worm at rest that reads", gfx_path));
    }

    auto island = stage_island(*level, banks->landscape, WIDTH, HEIGHT, GROUND);
    if (!island) {
        return std::unexpected(std::format("{} has no text.img that reads", THEME_LEVEL));
    }

    art.island = std::move(*island);
    for (const assets::PaletteRegistry* bank : {&banks->sprites, &banks->landscape}) {
        renderer::set_palette(art.palette, *bank, renderer::bank_colours(*bank));
    }

    return MenuStage(std::make_unique<Parts>(std::move(art), math::Lcg(seed).next()));
}

void MenuStage::advance(std::uint64_t now_ms) {
    const std::size_t steps = parts_->clock.advance(now_ms);
    for (std::size_t step = 0; step < steps; ++step) {
        parts_->step();
    }
}

void MenuStage::set_mood(StageMood mood) {
    Parts& parts = *parts_;
    if (mood == parts.mood) {
        return;
    }

    parts.mood = mood;
    if (mood == StageMood::NONE) {
        return;
    }

    parts.worm.react(moves_for(mood));
}

MenuFrame MenuStage::frame() {
    Parts& parts = *parts_;
    // Places are the picture's own pixels, from its top left.
    parts.driver.set_view_centre(Fixed::from_int(0), Fixed::from_int(0));
    parts.driver.set_clip_rect(Fixed::from_int(0), Fixed::from_int(0), Fixed::from_int(WIDTH), Fixed::from_int(HEIGHT));
    parts.draw(renderer::driver::FillRect{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT, .colour = CLEAR});
    // The island's picture is the frame's size, and centred as a sprite is.
    parts.draw(renderer::driver::DrawImage{.x = Fixed::from_int(WIDTH / 2),
                                           .y = Fixed::from_int(HEIGHT / 2),
                                           .image = ISLAND_PICTURE,
                                           .source_left = 0,
                                           .source_top = 0,
                                           .source_right = WIDTH,
                                           .source_bottom = HEIGHT,
                                           .blit_flags = 0});
    if (parts.grave) {
        parts.draw_sprite(*parts.grave, 0, GRAVE_X, parts.ground_at(GRAVE_X) + SUNK - GRAVE_OVER_FOOT);
    }

    const StagePose pose = parts.worm.pose();
    parts.draw_sprite(pose.sprite, pose.frame, WORM_X - WORM_LEFT_OF_BODY,
                      parts.ground_at(WORM_X) + SUNK - WORM_OVER_FOOT);

    return {.drawn = parts.raster.take(), .palette = parts.art.palette};
}

void MenuStage::forget_pictures() { parts_->raster.forget(); }

DrawBackend MenuStage::backend() const { return parts_->raster.backend(); }

void MenuStage::set_backend(DrawBackend backend) {
    if (backend != parts_->raster.backend()) {
        parts_->raster.reset(backend, WIDTH, HEIGHT);
    }
}

}  // namespace wh::game
