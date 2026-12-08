// SPDX-License-Identifier: GPL-3.0-or-later
// wh::game::LoadingScene: WA.exe's loading screen, black and then the CD icon
// at the loading's phase.
#include <world_ops.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/game/match/loading_scene.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/archive_builder.hh>
#include <support/captured_logs.hh>
#include <support/op_raster.hh>
#include <support/sprite_record.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::assets::Rgb;
using wh::game::DrawBackend;
using wh::game::LoadingScene;
using wh::game::MenuFrame;
using wh::game::testing::ops_of;
using wh::game::testing::pixels_of;
using wh::game::testing::same_pixels;
using wh::match_setup::test::SyntheticGame;
using wh::renderer::testing::FrameRecord;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::string_view GFX_ARCHIVE = "DATA\\Gfx\\Gfx0.dir";
constexpr std::int16_t ICON_SIZE = 4;
// The icon's two frames, in sprite_record's first and second colours.
constexpr Rgb FIRST_FRAME{.red = 1, .green = 7, .blue = 13};
constexpr Rgb SECOND_FRAME{.red = 2, .green = 14, .blue = 26};
constexpr Rgb BLACK{};
// A phase in the icon's second half: its second frame.
constexpr std::int32_t LATE_PHASE = 0xC000;

std::vector<std::uint8_t> icon() {
    const auto solid = [](std::uint8_t pixel) {
        return std::vector<std::uint8_t>(static_cast<std::size_t>(ICON_SIZE) * ICON_SIZE, pixel);
    };
    return wh::renderer::testing::sprite_record(
        ICON_SIZE, ICON_SIZE,
        {FrameRecord{.right = ICON_SIZE, .bottom = ICON_SIZE, .pixels = solid(1)},
         FrameRecord{.right = ICON_SIZE, .bottom = ICON_SIZE, .pixels = solid(2)}});
}

// A game folder whose Gfx0.dir holds `records`.
struct IconGame {
    explicit IconGame(const std::vector<wh::assets::test::ArchiveRecord>& records = {{"cdrom.spr", icon()}}) {
        game.archive(GFX_ARCHIVE, records);
    }

    [[nodiscard]] LoadingScene load(DrawBackend backend = DrawBackend::SDL) const {
        auto scene = LoadingScene::load(game.folder(), WIDTH, HEIGHT, backend);
        REQUIRE(scene);
        return std::move(*scene);
    }

    [[nodiscard]] std::string refusal() const {
        const auto scene = LoadingScene::load(game.folder(), WIDTH, HEIGHT, DrawBackend::SDL);
        REQUIRE_FALSE(scene);
        return scene.error();
    }

    SyntheticGame game;
};

// A frame's picture, run through the GPU's rules, as colours.
class Picture {
public:
    Picture(std::int32_t width, std::int32_t height) : surface_(width, height), width_(width) {}

    void draw(const MenuFrame& frame) {
        raster_.run(ops_of(frame.drawn), surface_);
        colours_.clear();

        for (const std::uint8_t index : surface_.pixels()) {
            colours_.push_back(frame.palette.at(index));
        }
    }

    [[nodiscard]] const wh::renderer::IndexedSurface& surface() const { return surface_; }

    [[nodiscard]] std::size_t count(Rgb colour) const {
        // count_if, not count: with clang-cl, MSVC's library does not build
        // a count of three-byte values.
        return static_cast<std::size_t>(
            std::ranges::count_if(colours_, [colour](Rgb entry) { return entry == colour; }));
    }

    [[nodiscard]] Rgb at(std::int32_t x, std::int32_t y) const {
        return colours_.at((static_cast<std::size_t>(y) * static_cast<std::size_t>(width_)) +
                           static_cast<std::size_t>(x));
    }

private:
    wh::renderer::IndexedSurface surface_;
    std::int32_t width_;
    wh::renderer::gpu::testing::OpRaster raster_;
    std::vector<Rgb> colours_;
};

constexpr std::size_t ICON_PIXELS = static_cast<std::size_t>(ICON_SIZE) * ICON_SIZE;
constexpr std::size_t ALL_PIXELS = static_cast<std::size_t>(WIDTH) * HEIGHT;

}  // namespace

TEST_CASE("the loading screen is black until a step is published, then the icon above the middle at its phase",
          "[game]") {
    const wh::testing::CapturedLogs logs;
    const IconGame files;
    LoadingScene scene = files.load();
    CHECK(scene.backend() == DrawBackend::SDL);
    Picture picture(WIDTH, HEIGHT);

    picture.draw(scene.frame());
    CHECK(picture.count(BLACK) == ALL_PIXELS);

    scene.show_phase(0);
    picture.draw(scene.frame());
    CHECK(picture.count(FIRST_FRAME) == ICON_PIXELS);
    CHECK(picture.count(BLACK) == ALL_PIXELS - ICON_PIXELS);
    // Across the middle, 48 pixels up.
    CHECK(picture.at(WIDTH / 2, (HEIGHT / 2) - 48) == FIRST_FRAME);
    CHECK(picture.at((WIDTH / 2) - (ICON_SIZE / 2), (HEIGHT / 2) - 48 - (ICON_SIZE / 2)) == FIRST_FRAME);

    scene.show_phase(LATE_PHASE);
    picture.draw(scene.frame());
    CHECK(picture.count(SECOND_FRAME) == ICON_PIXELS);
    CHECK(picture.count(FIRST_FRAME) == 0);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a Gfx0.dir without cdrom.spr shows black alone; one that doesn't open or read is no loading screen",
          "[game]") {
    SECTION("no icon") {
        const IconGame files({});
        LoadingScene scene = files.load();
        scene.show_phase(LATE_PHASE);
        Picture picture(WIDTH, HEIGHT);
        picture.draw(scene.frame());
        CHECK(picture.count(BLACK) == ALL_PIXELS);
    }

    SECTION("no Gfx0.dir") {
        const IconGame files;
        files.game.write(GFX_ARCHIVE, {});
        CHECK(files.refusal() == "DATA\\Gfx\\Gfx0.dir doesn't open");
    }

    SECTION("an icon that doesn't read") {
        const IconGame files({{"cdrom.spr", {1, 2, 3, 4}}});
        CHECK(files.refusal() == "cdrom.spr in DATA\\Gfx\\Gfx0.dir doesn't read");
    }
}

TEST_CASE("the loading screen drawn by the CPU is drawn as the SDL backend draws it, at a new size too", "[game]") {
    constexpr std::int32_t WIDER = 960;
    constexpr std::int32_t TALLER = 540;
    const IconGame files;
    LoadingScene on_sdl = files.load();
    LoadingScene on_cpu = files.load(DrawBackend::CPU);
    CHECK(on_cpu.backend() == DrawBackend::CPU);
    on_sdl.show_phase(LATE_PHASE);
    on_cpu.show_phase(LATE_PHASE);

    Picture picture(WIDTH, HEIGHT);
    picture.draw(on_sdl.frame());
    CHECK(same_pixels(pixels_of(on_cpu.frame().drawn), picture.surface()));
    CHECK(picture.count(SECOND_FRAME) == ICON_PIXELS);

    on_sdl.resize(WIDER, TALLER);
    on_cpu.resize(WIDER, TALLER);
    Picture wider(WIDER, TALLER);
    const MenuFrame resized = on_sdl.frame();
    // The new recorder sends the icon again.
    CHECK_FALSE(ops_of(resized.drawn).textures.empty());
    wider.draw(resized);
    CHECK(same_pixels(pixels_of(on_cpu.frame().drawn), wider.surface()));
    CHECK(wider.at(WIDER / 2, (TALLER / 2) - 48) == SECOND_FRAME);

    // The same backend again changes nothing; back on the SDL backend it
    // sends the icon again, for a GPU that holds none.
    on_cpu.set_backend(DrawBackend::CPU);
    CHECK(on_cpu.backend() == DrawBackend::CPU);
    on_cpu.set_backend(DrawBackend::SDL);
    const MenuFrame again = on_cpu.frame();
    CHECK_FALSE(ops_of(again.drawn).textures.empty());
    Picture back(WIDER, TALLER);
    back.draw(again);
    CHECK(same_pixels(back.surface(), wider.surface()));
}
