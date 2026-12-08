// SPDX-License-Identifier: GPL-3.0-or-later
#include <world_ops.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/menu/menu_stage.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/captured_logs.hh>
#include <support/menu_scene_files.hh>
#include <support/menu_stage_files.hh>
#include <support/op_raster.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

using wh::assets::Rgb;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::MenuFrame;
using wh::game::MenuStage;
using wh::game::StageMood;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::game::testing::same_pixels;
using wh::ids::Sprite;
using wh::match_setup::test::SyntheticGame;
using wh::testing::stage_frame_pixels;
using wh::testing::stage_ink;
using wh::testing::StageSpriteFile;

namespace {

constexpr std::uint32_t SEED = 7;
constexpr Rgb REST = stage_ink(wh::testing::STAGE_REST_INK);
constexpr Rgb GRAVE = stage_ink(wh::testing::STAGE_GRAVE_INK);
constexpr Rgb OTHER_GRAVE = stage_ink(wh::testing::STAGE_OTHER_GRAVE_INK);
constexpr Rgb DRAW = stage_ink(wh::testing::STAGE_DRAW_INK);
constexpr Rgb AIM = stage_ink(wh::testing::STAGE_AIM_INK);
constexpr Rgb JOY = stage_ink(wh::testing::STAGE_JOY_INK);
constexpr Rgb SALUTE = stage_ink(wh::testing::STAGE_SALUTE_INK);
constexpr Rgb RADIO = stage_ink(wh::testing::STAGE_RADIO_INK);
constexpr Rgb LOOK = stage_ink(wh::testing::STAGE_LOOK_INK);
// The bazooka's aim that points level, and how long a weapon stays out.
constexpr std::size_t LEVEL_AIM = 16;
constexpr std::size_t HELD_STEPS = 75;
// Seeds enough for each of the files' graves to be picked.
constexpr std::uint32_t SEEDS = 16;
// Seeds enough for each grave to come with a first fidget at an odd step and
// at an even one, and the steps no worm fidgets before and every worm has
// fidgeted by.
constexpr std::uint32_t FIDGET_SEEDS = 16;
constexpr std::size_t FIRST_FIDGET_FROM = 100;
constexpr std::size_t FIRST_FIDGET_BY = 350;
constexpr std::size_t FIDGET_FRAMES = 3;

// A game folder with the stage's files, each of which a test may spoil.
struct StageGame {
    explicit StageGame(const std::vector<StageSpriteFile>& sprites = wh::testing::stage_sprite_files()) {
        wh::testing::install_menu_stage_files(game, sprites);
    }

    [[nodiscard]] MenuStage load(std::uint32_t seed = SEED) const {
        auto stage = MenuStage::load(game.folder(), seed);
        REQUIRE(stage);
        return std::move(*stage);
    }

    [[nodiscard]] std::string refusal() const {
        const auto stage = MenuStage::load(game.folder(), SEED);
        REQUIRE_FALSE(stage);
        return stage.error();
    }

    SyntheticGame game;
};

// A frame's picture, run through the GPU's rules.
class Picture {
public:
    void draw(const MenuFrame& frame) {
        raster_.run(ops_of(frame.drawn), surface_);
        palette_ = frame.palette;
    }

    [[nodiscard]] std::uint8_t index(std::int32_t x, std::int32_t y) const { return surface_.at(x, y); }

    [[nodiscard]] const wh::renderer::IndexedSurface& surface() const { return surface_; }

    [[nodiscard]] std::size_t count(Rgb colour) const {
        std::size_t count = 0;
        for (const std::uint8_t index : surface_.pixels()) {
            if (palette_.at(index) == colour) {
                ++count;
            }
        }

        return count;
    }

    // The first column with a pixel in `colour`; the picture's width when
    // none has.
    [[nodiscard]] std::int32_t left_of(Rgb colour) const {
        for (std::int32_t x = 0; x < MenuStage::WIDTH; ++x) {
            for (std::int32_t y = 0; y < MenuStage::HEIGHT; ++y) {
                if (palette_.at(surface_.at(x, y)) == colour) {
                    return x;
                }
            }
        }

        return MenuStage::WIDTH;
    }

private:
    wh::renderer::IndexedSurface surface_{MenuStage::WIDTH, MenuStage::HEIGHT};
    wh::renderer::gpu::testing::OpRaster raster_;
    wh::renderer::Palette palette_{};
};

// A stage whose clock runs, a step at a time, with the picture of its frames.
class Shown {
public:
    explicit Shown(MenuStage&& stage) : stage_(std::move(stage)) { stage_.advance(now_ms_); }

    [[nodiscard]] MenuStage& stage() { return stage_; }

    // The stage `steps` steps on, drawn.
    const Picture& after(std::size_t steps) {
        for (std::size_t step = 0; step < steps; ++step) {
            now_ms_ += FrameClock::FRAME_MS;
            stage_.advance(now_ms_);
        }

        picture_.draw(stage_.frame());
        return picture_;
    }

private:
    MenuStage stage_;
    std::uint64_t now_ms_ = 1000;
    Picture picture_;
};

}  // namespace

TEST_CASE("a frame of the menu's stage draws the island, a grave and a worm, clear around them", "[game]") {
    const wh::testing::CapturedLogs logs;
    const StageGame files;
    MenuStage stage = files.load();
    const MenuFrame frame = stage.frame();
    REQUIRE_FALSE(ops_of(frame.drawn).ops.empty());

    Picture picture;
    picture.draw(frame);
    CHECK(picture.count(wh::testing::STAGE_ROCK) > static_cast<std::size_t>(MenuStage::WIDTH));
    CHECK(picture.count(wh::testing::STAGE_TURF) > static_cast<std::size_t>(MenuStage::WIDTH));
    // One grave and the worm whole, at its first frame, over the island.
    CHECK(picture.count(GRAVE) + picture.count(OTHER_GRAVE) == stage_frame_pixels(0));
    CHECK(picture.count(REST) == stage_frame_pixels(0));
    // The sky shows at the picture's corners.
    CHECK(picture.index(0, 0) == MenuStage::CLEAR);
    CHECK(picture.index(MenuStage::WIDTH - 1, 0) == MenuStage::CLEAR);
    CHECK(picture.index(0, MenuStage::HEIGHT - 1) == MenuStage::CLEAR);
    CHECK(picture.index(MenuStage::WIDTH - 1, MenuStage::HEIGHT - 1) == MenuStage::CLEAR);
    CHECK(logs.warnings().empty());
}

TEST_CASE("the stage's grave stands left of its worm, both on the picture's middle half", "[game]") {
    const StageGame files;
    Picture picture;
    for (std::uint32_t seed = 0; seed < SEEDS; ++seed) {
        CAPTURE(seed);
        MenuStage stage = files.load(seed);
        picture.draw(stage.frame());
        const std::int32_t grave = std::min(picture.left_of(GRAVE), picture.left_of(OTHER_GRAVE));
        const std::int32_t worm = picture.left_of(REST);
        CHECK(grave > MenuStage::WIDTH / 4);
        CHECK(worm > grave + wh::testing::STAGE_SPRITE_WIDTH);
        CHECK(worm + wh::testing::STAGE_SPRITE_WIDTH < MenuStage::WIDTH * 3 / 4);
    }
}

TEST_CASE("the stage's grave is picked by its seed among the graves the game has", "[game]") {
    const StageGame files;
    Picture picture;
    std::set<bool> first_picked;
    for (std::uint32_t seed = 0; seed < SEEDS; ++seed) {
        CAPTURE(seed);
        MenuStage stage = files.load(seed);
        picture.draw(stage.frame());
        const bool first = picture.count(GRAVE) == stage_frame_pixels(0);
        CHECK(picture.count(OTHER_GRAVE) == (first ? 0 : stage_frame_pixels(0)));
        first_picked.insert(first);

        // The same seed, the same grave.
        MenuStage again = files.load(seed);
        picture.draw(again.frame());
        CHECK((picture.count(GRAVE) == stage_frame_pixels(0)) == first);
    }

    CHECK(first_picked.size() == 2);

    // The one grave a game has, whatever the seed.
    std::vector<StageSpriteFile> sprites = wh::testing::stage_sprite_files();
    std::erase_if(sprites, [](const StageSpriteFile& file) { return file.sprite == Sprite::GRAVE1; });
    const StageGame one_grave(sprites);
    for (std::uint32_t seed = 0; seed < SEEDS; ++seed) {
        CAPTURE(seed);
        MenuStage stage = one_grave.load(seed);
        picture.draw(stage.frame());
        CHECK(picture.count(OTHER_GRAVE) == stage_frame_pixels(0));
    }
}

TEST_CASE("the stage's grave tells nothing of when its worm first fidgets", "[game]") {
    // Every short fidget has a sprite, so the first one shows.
    std::vector<StageSpriteFile> sprites = wh::testing::stage_sprite_files();
    for (const Sprite sprite : {Sprite::WBLINK1, Sprite::WBLINK2, Sprite::WGLNCE1, Sprite::WGLNCE2, Sprite::WULOOK}) {
        sprites.push_back({.sprite = sprite, .ink = wh::testing::STAGE_LOOK_INK, .frames = FIDGET_FRAMES});
    }

    const StageGame files(sprites);
    // Which grave, with whether the first fidget's step is odd.
    std::set<std::pair<bool, bool>> seen;
    for (std::uint32_t seed = 0; seed < FIDGET_SEEDS; ++seed) {
        CAPTURE(seed);
        Shown shown(files.load(seed));
        const bool first_grave = shown.after(0).count(GRAVE) == stage_frame_pixels(0);
        // The steps before any worm's first fidget need no picture.
        std::size_t step = FIRST_FIDGET_FROM;
        REQUIRE(shown.after(step - 1).count(REST) != 0);
        while (step <= FIRST_FIDGET_BY && shown.after(1).count(REST) != 0) {
            ++step;
        }

        REQUIRE(step <= FIRST_FIDGET_BY);
        seen.insert({first_grave, step % 2 == 1});
    }

    // Either grave comes with either.
    CHECK(seen.size() == 4);
}

TEST_CASE("the stage's worm breathes 50 steps a second on the app's time", "[game]") {
    constexpr std::uint64_t START_MS = 1000;
    const StageGame files;
    MenuStage stage = files.load();
    Picture picture;

    // The first time only starts the clock, and the same time again moves
    // nothing.
    stage.advance(START_MS);
    picture.draw(stage.frame());
    CHECK(picture.count(REST) == stage_frame_pixels(0));
    stage.advance(START_MS);
    picture.draw(stage.frame());
    CHECK(picture.count(REST) == stage_frame_pixels(0));

    stage.advance(START_MS + FrameClock::FRAME_MS);
    picture.draw(stage.frame());
    CHECK(picture.count(REST) == stage_frame_pixels(1));
    stage.advance(START_MS + (3 * FrameClock::FRAME_MS));
    picture.draw(stage.frame());
    CHECK(picture.count(REST) == stage_frame_pixels(3));
}

TEST_CASE("Local Game lit, the stage's worm draws a bazooka, holds it level, and puts it away", "[game]") {
    const StageGame files;
    Shown shown(files.load());
    shown.stage().set_mood(StageMood::LOCAL);

    // Out over the sprite's four frames.
    CHECK(shown.after(1).count(DRAW) == stage_frame_pixels(0));
    CHECK(shown.after(3).count(DRAW) == stage_frame_pixels(3));
    // Held at the aim's level frame.
    CHECK(shown.after(1).count(AIM) == stage_frame_pixels(LEVEL_AIM));
    CHECK(shown.after(HELD_STEPS - 1).count(AIM) == stage_frame_pixels(LEVEL_AIM));
    // And away, last frame first.
    const Picture& away = shown.after(1);
    CHECK(away.count(AIM) == 0);
    CHECK(away.count(DRAW) == stage_frame_pixels(3));
    CHECK(shown.after(3).count(DRAW) == stage_frame_pixels(0));
    const Picture& rest = shown.after(1);
    CHECK(rest.count(DRAW) == 0);
    CHECK(rest.count(REST) > 0);
}

TEST_CASE("each of the page's other controls has the stage's worm do something of its own", "[game]") {
    struct Reaction {
        StageMood mood;
        Rgb ink;
        // How many steps its sprites play.
        std::size_t steps;
    };

    // The radio out, three calls and away, two frames each; a peek and a
    // look, three frames there and back each; two salutes and four jumps of
    // three frames.
    const std::vector<Reaction> reactions{{.mood = StageMood::WORMNET, .ink = RADIO, .steps = 10},
                                          {.mood = StageMood::STEAM, .ink = LOOK, .steps = 10},
                                          {.mood = StageMood::TEAMS, .ink = SALUTE, .steps = 6},
                                          {.mood = StageMood::PLAY, .ink = JOY, .steps = 12}};
    const StageGame files;
    for (const Reaction& reaction : reactions) {
        CAPTURE(std::to_underlying(reaction.mood));
        Shown shown(files.load());
        CHECK(shown.after(1).count(reaction.ink) == 0);

        shown.stage().set_mood(reaction.mood);
        CHECK(shown.after(1).count(reaction.ink) == stage_frame_pixels(0));
        const Picture& last = shown.after(reaction.steps - 1);
        CHECK(last.count(reaction.ink) > 0);
        CHECK(last.count(REST) == 0);
        const Picture& rest = shown.after(1);
        CHECK(rest.count(reaction.ink) == 0);
        CHECK(rest.count(REST) > 0);
    }
}

TEST_CASE("the same mood again doesn't start the stage's worm over, and none leaves it at it", "[game]") {
    const StageGame files;
    Shown shown(files.load());
    shown.stage().set_mood(StageMood::PLAY);
    CHECK(shown.after(2).count(JOY) == stage_frame_pixels(1));

    shown.stage().set_mood(StageMood::PLAY);
    CHECK(shown.after(1).count(JOY) == stage_frame_pixels(2));
    shown.stage().set_mood(StageMood::NONE);
    CHECK(shown.after(1).count(JOY) == stage_frame_pixels(0));

    // And lit again after another, it starts over.
    shown.stage().set_mood(StageMood::PLAY);
    CHECK(shown.after(1).count(JOY) == stage_frame_pixels(0));
    CHECK(shown.after(1).count(JOY) == stage_frame_pixels(1));
}

TEST_CASE("a stage whose game has only a worm at rest shows it at rest whatever is lit, with no grave", "[game]") {
    constexpr std::size_t A_WHILE = 10;
    const wh::testing::CapturedLogs logs;
    const StageGame files({{.sprite = Sprite::WBRTH1,
                            .ink = wh::testing::STAGE_REST_INK,
                            .frames = 4,
                            .playback = wh::testing::STAGE_THERE_AND_BACK}});
    Shown shown(files.load());
    for (const StageMood mood :
         {StageMood::LOCAL, StageMood::WORMNET, StageMood::STEAM, StageMood::TEAMS, StageMood::PLAY}) {
        shown.stage().set_mood(mood);
        const Picture& picture = shown.after(A_WHILE);
        CHECK(picture.count(REST) > stage_frame_pixels(3) - 1);
        CHECK(picture.count(GRAVE) + picture.count(OTHER_GRAVE) == 0);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("a game folder without the stage's files makes no stage, and says which", "[game]") {
    const SyntheticGame none;
    {
        const auto stage = MenuStage::load(none.folder(), SEED);
        REQUIRE_FALSE(stage);
        CHECK(stage.error() == "DATA\\Gfx\\Gfx0.dir doesn't open");
    }

    const StageGame no_level;
    no_level.game.write(wh::testing::STAGE_THEME_LEVEL, {1, 2, 3});
    CHECK(no_level.refusal() == "DATA\\Level\\-Farm\\Level.dir doesn't open");

    const StageGame no_rock;
    no_rock.game.archive(wh::testing::STAGE_THEME_LEVEL, {wh::testing::stage_grass_record()});
    CHECK(no_rock.refusal() == "DATA\\Level\\-Farm\\Level.dir has no text.img that reads");

    // The clouds alone, and a worm at rest that is no sprite.
    const StageGame no_worm({});
    CHECK(no_worm.refusal() == "DATA\\Gfx\\Gfx0.dir has no worm at rest that reads");
    const StageGame spoilt;
    spoilt.game.archive(wh::testing::MENU_GFX_ARCHIVE, {{"wbrth1.spr", {1, 2, 3, 4}}});
    CHECK(spoilt.refusal() == "DATA\\Gfx\\Gfx0.dir has no worm at rest that reads");
}

TEST_CASE("a frame after the stage's pictures were forgotten sends them all again", "[game]") {
    const StageGame files;
    MenuStage stage = files.load();
    const std::size_t sent = ops_of(stage.frame().drawn).textures.size();
    CHECK(sent > 0);
    CHECK(ops_of(stage.frame().drawn).textures.empty());

    stage.forget_pictures();
    const MenuFrame again = stage.frame();
    CHECK(ops_of(again.drawn).textures.size() == sent);
    Picture picture;
    picture.draw(again);
    CHECK(picture.count(REST) == stage_frame_pixels(0));
}

TEST_CASE("the menu's stage drawn by the CPU is drawn as the SDL backend draws it, and needs no GPU", "[game]") {
    const StageGame files;
    MenuStage on_sdl = files.load();
    MenuStage on_cpu = files.load();
    CHECK(on_cpu.backend() == DrawBackend::SDL);
    on_cpu.set_backend(DrawBackend::CPU);
    CHECK(on_cpu.backend() == DrawBackend::CPU);
    Picture picture;
    const MenuFrame first = on_sdl.frame();
    const std::size_t sent = ops_of(first.drawn).textures.size();
    picture.draw(first);
    CHECK(same_pixels(pixels_of(on_cpu.frame().drawn), picture.surface()));
    CHECK(picture.count(REST) == stage_frame_pixels(0));

    // Its pixels are no GPU's to lose.
    on_cpu.forget_pictures();
    CHECK(same_pixels(pixels_of(on_cpu.frame().drawn), picture.surface()));

    // Back on the SDL backend it sends every picture again.
    on_cpu.set_backend(DrawBackend::SDL);
    const MenuFrame again = on_cpu.frame();
    CHECK(ops_of(again.drawn).textures.size() == sent);
    Picture shown;
    shown.draw(again);
    CHECK(same_pixels(shown.surface(), picture.surface()));
}
