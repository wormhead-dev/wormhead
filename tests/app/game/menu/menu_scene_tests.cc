// SPDX-License-Identifier: GPL-3.0-or-later
#include <world_ops.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/captured_logs.hh>
#include <support/menu_scene_files.hh>
#include <support/op_raster.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using wh::assets::Rgb;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::MenuFrame;
using wh::game::MenuScene;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::game::testing::same_pixels;
using wh::match_setup::test::SyntheticGame;
using wh::testing::MENU_CLOUD;
using wh::testing::MENU_CLOUD_HEIGHT;
using wh::testing::MENU_CLOUD_WIDTH;
using wh::testing::MENU_GFX_ARCHIVE;
using wh::testing::menu_gfx_records;
using wh::testing::MENU_SKY_BOTTOM;
using wh::testing::MENU_SKY_TOP;
using wh::testing::MENU_THEME_LEVEL;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;

// A game folder with the scene's files, each of which a test may spoil.
struct SceneGame {
    SceneGame() { wh::testing::install_menu_scene_files(game); }

    [[nodiscard]] MenuScene load() const {
        auto scene = MenuScene::load(game.folder(), WIDTH, HEIGHT);
        REQUIRE(scene);
        return std::move(*scene);
    }

    [[nodiscard]] std::string refusal() const {
        const auto scene = MenuScene::load(game.folder(), WIDTH, HEIGHT);
        REQUIRE_FALSE(scene);
        return scene.error();
    }

    SyntheticGame game;
};

// A frame's picture, run through the GPU's rules, as colours.
class Picture {
public:
    Picture(std::int32_t width, std::int32_t height) : surface_(width, height) {}

    void draw(const MenuFrame& frame) {
        raster_.run(ops_of(frame.drawn), surface_);
        colours_.clear();

        for (const std::uint8_t index : surface_.pixels()) {
            colours_.push_back(frame.palette.at(index));
        }
    }

    [[nodiscard]] const std::vector<Rgb>& colours() const { return colours_; }

    [[nodiscard]] const wh::renderer::IndexedSurface& surface() const { return surface_; }

    // The pixels in `colour`, from the `first`th on.
    [[nodiscard]] std::size_t count(Rgb colour, std::size_t first = 0) const {
        std::size_t count = 0;

        for (std::size_t at = first; at < colours_.size(); ++at) {
            if (colours_[at] == colour) {
                ++count;
            }
        }

        return count;
    }

private:
    wh::renderer::IndexedSurface surface_;
    wh::renderer::gpu::testing::OpRaster raster_;
    std::vector<Rgb> colours_;
};

}  // namespace

TEST_CASE("a frame of the menu's scene draws the sky over the picture, and the clouds over the sky", "[game]") {
    const wh::testing::CapturedLogs logs;
    const SceneGame files;
    MenuScene scene = files.load();
    scene.advance(0);
    const MenuFrame frame = scene.frame();
    REQUIRE_FALSE(ops_of(frame.drawn).ops.empty());

    Picture picture(WIDTH, HEIGHT);
    picture.draw(frame);

    // Above the gradient its first colour, and then the gradient itself.
    CHECK(picture.colours().front() == MENU_SKY_TOP);
    CHECK(picture.count(MENU_SKY_TOP) > static_cast<std::size_t>(WIDTH));
    CHECK(picture.count(MENU_SKY_BOTTOM) > static_cast<std::size_t>(WIDTH));
    // The clouds are in the picture's top half.
    CHECK(picture.count(MENU_CLOUD) > static_cast<std::size_t>(MENU_CLOUD_WIDTH) * MENU_CLOUD_HEIGHT);
    CHECK(picture.count(MENU_CLOUD, picture.colours().size() / 2) == 0);
    CHECK(logs.warnings().empty());
}

TEST_CASE("the menu's clouds move 50 steps a second, and a frame draws them where they are", "[game]") {
    constexpr std::uint64_t START_MS = 1000;
    constexpr std::uint64_t SECOND_MS = 1000;
    const SceneGame files;
    MenuScene scene = files.load();
    Picture picture(WIDTH, HEIGHT);

    // The first time only starts the clock, and the same time again moves
    // nothing.
    scene.advance(START_MS);
    picture.draw(scene.frame());
    const std::vector<Rgb> start = picture.colours();
    scene.advance(START_MS);
    picture.draw(scene.frame());
    CHECK(picture.colours() == start);

    // A second on, they have drifted.
    for (std::uint64_t now = START_MS; now <= START_MS + SECOND_MS; now += FrameClock::FRAME_MS) {
        scene.advance(now);
    }
    picture.draw(scene.frame());
    CHECK(picture.colours() != start);
    CHECK(picture.count(MENU_CLOUD) > 0);
}

TEST_CASE("a resized scene draws the sky and its clouds at its new size", "[game]") {
    constexpr std::int32_t WIDER = 960;
    constexpr std::int32_t TALLER = 540;
    const wh::testing::CapturedLogs logs;
    const SceneGame files;
    MenuScene scene = files.load();
    scene.advance(0);
    static_cast<void>(scene.frame());

    scene.resize(WIDER, TALLER);
    // The new recorder sends its pictures again: the strips and the clouds.
    const MenuFrame frame = scene.frame();
    CHECK_FALSE(ops_of(frame.drawn).textures.empty());
    Picture picture(WIDER, TALLER);
    picture.draw(frame);
    CHECK(picture.colours().front() == MENU_SKY_TOP);
    CHECK(picture.count(MENU_SKY_BOTTOM) > static_cast<std::size_t>(WIDER));
    CHECK(picture.count(MENU_CLOUD) > 0);

    // And on, stepping on the wider map.
    for (std::uint64_t now = 0; now <= FrameClock::MOST_GAP_MS; now += FrameClock::FRAME_MS) {
        scene.advance(now);
    }
    picture.draw(scene.frame());
    CHECK(picture.count(MENU_SKY_BOTTOM) > static_cast<std::size_t>(WIDER));
    CHECK(picture.count(MENU_CLOUD) > 0);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a game folder without the scene's files is no scene, and says what it lacks", "[game]") {
    SECTION("no Gfx0.dir") {
        const SceneGame files;
        files.game.write(MENU_GFX_ARCHIVE, {});
        CHECK(files.refusal() == "DATA\\Gfx\\Gfx0.dir doesn't open");
    }

    SECTION("no theme") {
        const SceneGame files;
        files.game.write(MENU_THEME_LEVEL, {});
        CHECK(files.refusal() == "DATA\\Level\\-Beach\\Level.dir doesn't open");
    }

    SECTION("no gradient") {
        const SceneGame files;
        files.game.archive(MENU_THEME_LEVEL, {});
        CHECK(files.refusal() == "DATA\\Level\\-Beach\\Level.dir has no gradient.img that reads");
    }

    SECTION("a cloud missing") {
        const SceneGame files;
        files.game.archive(MENU_GFX_ARCHIVE, wh::match_setup::test::without_record(menu_gfx_records(), "cloudm.spr"));
        CHECK(files.refusal() == "DATA\\Gfx\\Gfx0.dir has no cloudm.spr");
    }

    SECTION("a cloud that doesn't read") {
        const SceneGame files;
        files.game.write(MENU_GFX_ARCHIVE,
                         wh::match_setup::test::archive_with_record_outside(menu_gfx_records(), "cloudl.spr"));
        CHECK(files.refusal() == "cloudl.spr in DATA\\Gfx\\Gfx0.dir doesn't read");
    }
}

TEST_CASE("the menu's scene drawn by the CPU is drawn as the SDL backend draws it, at a new size too", "[game]") {
    constexpr std::int32_t WIDER = 960;
    constexpr std::int32_t TALLER = 540;
    const SceneGame files;
    MenuScene on_sdl = files.load();
    MenuScene on_cpu = files.load();
    CHECK(on_cpu.backend() == DrawBackend::SDL);
    on_cpu.set_backend(DrawBackend::CPU);
    CHECK(on_cpu.backend() == DrawBackend::CPU);
    on_sdl.advance(0);
    on_cpu.advance(0);
    Picture picture(WIDTH, HEIGHT);
    picture.draw(on_sdl.frame());
    const MenuFrame drawn = on_cpu.frame();
    CHECK(same_pixels(pixels_of(drawn.drawn), picture.surface()));
    CHECK(picture.count(MENU_CLOUD) > 0);

    on_sdl.resize(WIDER, TALLER);
    on_cpu.resize(WIDER, TALLER);
    Picture wider(WIDER, TALLER);
    wider.draw(on_sdl.frame());
    CHECK(same_pixels(pixels_of(on_cpu.frame().drawn), wider.surface()));

    // Back on the SDL backend it sends its pictures again, for a GPU that
    // holds none.
    on_cpu.set_backend(DrawBackend::SDL);
    Picture again(WIDER, TALLER);
    again.draw(on_cpu.frame());
    CHECK(again.colours() == wider.colours());
}
