// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_access.hh>
#include <screens/loading_screen.hh>
#include <screens/match_screen.hh>
#include <screens/menu_screen.hh>
#include <screens/menu_world.hh>
#include <screens/screen.hh>

#include <wh/app/app.hh>
#include <wh/app/game_files.hh>
#include <wh/app/settings.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/window.hh>

#include <support/captured_logs.hh>
#include <support/gpu_support.hh>
#include <support/installed_schemes.hh>
#include <support/menu_scene_files.hh>
#include <support/menu_sound_files.hh>
#include <support/menu_stage_files.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::app::App;
using wh::app::LoadingScreen;
using wh::app::MatchScreen;
using wh::app::MenuScreen;
using wh::app::MenuWorld;
using wh::app::Settings;
using wh::app::test::AppAccess;
using wh::assets::Rgb;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::Match;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::gpu::testing::wait_for;
using wh::match_setup::test::SyntheticGame;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::PixelSize;
using wh::sdl::SwapchainTexture;
using wh::sdl::Visibility;
using wh::testing::MENU_CLOUD;
using wh::testing::MENU_SKY_TOP;

namespace {

constexpr PixelSize SIZE{.width = 640, .height = 480};
// Twice the picture's 540 rows: drawn at twice the size.
constexpr PixelSize DOUBLED{.width = 1280, .height = 1080};
// A row and a column more: a picture of 641 by 541, each of its pixels two by
// two on the screen, the last row and column cut by its edges.
constexpr PixelSize ODD{.width = 1281, .height = 1081};
constexpr std::int32_t ODD_SCALE = 2;
// Red, green, blue and alpha a pixel, in that order.
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::size_t CHANNELS = 4;

// A game folder with the scene's files, the primary archive the app looks
// for to know a folder has the game, and the menu's sounds.
struct SceneGame {
    SceneGame() {
        wh::testing::install_menu_scene_files(game);
        game.archive(wh::app::GAME_GRAPHICS, {});
        wh::test::write_button_sounds(game.folder().root());
    }

    [[nodiscard]] std::filesystem::path folder() const { return game.folder().root(); }

    SyntheticGame game;
};

SwapchainTexture screen_of(const GPUTexture& target, const PixelSize& size) {
    return {.texture = target.get(),
            .width = static_cast<std::uint32_t>(size.width),
            .height = static_cast<std::uint32_t>(size.height)};
}

// The world drawn once at `now_ms` on a target of `size`, read back, a row
// after another.
std::vector<Rgb> drawn(MenuWorld& world, const GPU& gpu, const PixelSize& size, std::uint64_t now_ms) {
    const GPUTexture target = target_texture(gpu, FORMAT, size.width, size.height);
    world.advance(now_ms);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(world.draw(gpu.device, commands, screen_of(target, size)));
    must(commands.submit());
    wait_for(gpu);

    const std::vector<std::uint8_t> bytes = read_back(gpu, target.get(), size.width, size.height, CHANNELS);
    std::vector<Rgb> colours;
    for (std::size_t pixel = 0; pixel + CHANNELS <= bytes.size(); pixel += CHANNELS) {
        colours.push_back({.red = bytes[pixel], .green = bytes[pixel + 1], .blue = bytes[pixel + 2]});
    }

    return colours;
}

std::size_t count_of(const std::vector<Rgb>& colours, Rgb colour) {
    return static_cast<std::size_t>(std::ranges::count_if(colours, [colour](Rgb seen) { return seen == colour; }));
}

// What the logs warned, so a check shows it.
std::vector<std::string> warned(const wh::testing::CapturedLogs& logs) {
    std::vector<std::string> texts;
    for (const wh::testing::Logged& warning : logs.warnings()) {
        texts.push_back(warning.text);
    }

    return texts;
}

// Whether each run of `colour` along the rows of a picture `size` pixels
// starts on a multiple of `scale` and is a multiple of it long, but where
// the screen's right edge cuts it.
bool runs_on_squares(const std::vector<Rgb>& colours, const PixelSize& size, Rgb colour, std::int32_t scale) {
    for (std::int32_t y = 0; y < size.height; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width);
        std::int32_t x = 0;
        while (x < size.width) {
            if (colours[row + static_cast<std::size_t>(x)] != colour) {
                ++x;
                continue;
            }

            const std::int32_t start = x;
            while (x < size.width && colours[row + static_cast<std::size_t>(x)] == colour) {
                ++x;
            }

            if (start % scale != 0 || (x < size.width && (x - start) % scale != 0)) {
                return false;
            }
        }
    }

    return true;
}

void press_escape() {
    for (const bool down : {true, false}) {
        SDL_Event event{};
        event.type = static_cast<Uint32>(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
        event.key.scancode = SDL_SCANCODE_ESCAPE;
        event.key.key = SDLK_ESCAPE;
        event.key.down = down;
        REQUIRE(SDL_PushEvent(&event));
    }
}

}  // namespace

TEST_CASE("the menu's world draws the sky and its clouds over the whole screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const SceneGame game;
    const GPU gpu = make_gpu();
    MenuWorld world = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));

    const std::vector<Rgb> colours = drawn(world, gpu, SIZE, 0);
    CHECK(colours.front() == MENU_SKY_TOP);
    CHECK(count_of(colours, MENU_CLOUD) > 0);
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the menu's world moves its clouds on the app's time", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t START_MS = 1000;
    constexpr std::uint64_t SECOND_MS = 1000;
    const SceneGame game;
    const GPU gpu = make_gpu();
    MenuWorld world = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));

    const std::vector<Rgb> start = drawn(world, gpu, SIZE, START_MS);
    CHECK(drawn(world, gpu, SIZE, START_MS) == start);
    for (std::uint64_t now = START_MS; now < START_MS + SECOND_MS; now += FrameClock::FRAME_MS) {
        world.advance(now);
    }
    const std::vector<Rgb> later = drawn(world, gpu, SIZE, START_MS + SECOND_MS);
    CHECK(later != start);
    CHECK(count_of(later, MENU_CLOUD) > 0);
}

TEST_CASE("the menu's world follows the screen's size, a pixel of its picture a square of the screen's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const SceneGame game;
    const GPU gpu = make_gpu();
    MenuWorld world = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    static_cast<void>(drawn(world, gpu, SIZE, 0));

    const std::vector<Rgb> doubled = drawn(world, gpu, DOUBLED, FrameClock::FRAME_MS);
    CHECK(doubled.front() == MENU_SKY_TOP);
    CHECK(count_of(doubled, MENU_CLOUD) > 0);
    CHECK(runs_on_squares(doubled, DOUBLED, MENU_CLOUD, 2));

    // On a screen the picture doesn't divide, the squares stay whole and
    // the screen's edges cut the last of them.
    const std::vector<Rgb> odd = drawn(world, gpu, ODD, 2 * FrameClock::FRAME_MS);
    CHECK(odd.front() == MENU_SKY_TOP);
    CHECK(count_of(odd, MENU_CLOUD) > 0);
    CHECK(runs_on_squares(odd, ODD, MENU_CLOUD, ODD_SCALE));

    // And back, on a target that holds none of the pictures again.
    const std::vector<Rgb> again = drawn(world, gpu, SIZE, 3 * FrameClock::FRAME_MS);
    CHECK(again.front() == MENU_SKY_TOP);
    CHECK(count_of(again, MENU_CLOUD) > 0);
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the menu's world drawn by the CPU shows its sky as the GPU does, at a new size too, and back", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const SceneGame game;
    const GPU gpu = make_gpu();
    MenuWorld on_gpu = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    MenuWorld on_cpu = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    REQUIRE(on_cpu.set_backend(gpu.device, DrawBackend::CPU));
    const std::vector<Rgb> colours = drawn(on_cpu, gpu, SIZE, 0);
    CHECK(colours == drawn(on_gpu, gpu, SIZE, 0));
    CHECK(count_of(colours, MENU_CLOUD) > 0);
    CHECK(drawn(on_cpu, gpu, DOUBLED, FrameClock::FRAME_MS) == drawn(on_gpu, gpu, DOUBLED, FrameClock::FRAME_MS));

    // Back on the GPU, which holds none of the sky's pictures yet.
    REQUIRE(on_cpu.set_backend(gpu.device, DrawBackend::SDL));
    CHECK(drawn(on_cpu, gpu, SIZE, 2 * FrameClock::FRAME_MS) == drawn(on_gpu, gpu, SIZE, 2 * FrameClock::FRAME_MS));
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the menu's world made for the CPU draws its sky as the GPU does from its first frame", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const SceneGame game;
    const GPU gpu = make_gpu();
    MenuWorld on_gpu = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    MenuWorld on_cpu = must(MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::CPU));
    CHECK(drawn(on_cpu, gpu, SIZE, 0) == drawn(on_gpu, gpu, SIZE, 0));
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("a game folder without the menu's sky makes no world, and says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const SceneGame game;
    game.game.archive(wh::testing::MENU_THEME_LEVEL, {});
    const GPU gpu = make_gpu();
    const auto world = MenuWorld::create(game.folder(), gpu.device, FORMAT, SIZE, DrawBackend::SDL);
    REQUIRE_FALSE(world);
    CHECK(world.error() == "DATA\\Level\\-Beach\\Level.dir has no gradient.img that reads");
}

TEST_CASE("the app's menu is drawn over the sky of the game's folder", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const SceneGame game;
    // The menu's stage is of the game's folder too.
    wh::testing::install_menu_stage_files(game.game);
    Settings settings;
    settings.game.folder = game.folder();
    App app =
        App::create({.settings = settings, .game_folder = game.folder(), .visibility = Visibility::HIDDEN}).value();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_world());

    app.advance(0);
    app.advance(FrameClock::FRAME_MS);
    CHECK(app.draw().has_value());
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_world());
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the menu's world moves on while a match loads in the modern way", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t START_MS = 1000;
    constexpr std::uint64_t SECOND_MS = 1000;
    const SceneGame game;
    Settings settings;
    settings.game.folder = game.folder();
    App app =
        App::create({.settings = settings, .game_folder = game.folder(), .visibility = Visibility::HIDDEN}).value();
    app.advance(START_MS);
    std::promise<void> load;
    const std::shared_future<void> may_load = load.get_future().share();
    AppAccess::load_match(app,
                          [may_load](const wh::game::MatchLoadSteps& /*steps*/) -> std::expected<Match, std::string> {
                              may_load.wait();
                              return std::unexpected("the test stops it");
                          },
                          {.replay_row = std::nullopt});
    const auto* loading = std::get_if<LoadingScreen>(&AppAccess::screen(app));
    REQUIRE(loading != nullptr);
    REQUIRE(loading->modern());

    // A second of the loading's frames: the clouds have moved.
    const auto start = AppAccess::drawn_world(app);
    REQUIRE(start.has_value());
    for (std::uint64_t now = START_MS; now <= START_MS + SECOND_MS; now += FrameClock::FRAME_MS) {
        app.advance(now);
        app.handle_events();
    }

    REQUIRE(std::holds_alternative<LoadingScreen>(AppAccess::screen(app)));
    const auto later = AppAccess::drawn_world(app);
    REQUIRE(later.has_value());
    const bool moved = *later != *start;
    CHECK(moved);

    load.set_value();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
}

TEST_CASE("without the game's files the menu has no sky, and no warning says so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    App app = App::create({.visibility = Visibility::HIDDEN}).value();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(std::get<MenuScreen>(AppAccess::screen(app)).has_world());
    CHECK(app.draw().has_value());
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("a game folder whose sky doesn't load leaves the menu without one, with a warning", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const SceneGame game;
    game.game.archive(wh::testing::MENU_GFX_ARCHIVE, {});
    const wh::testing::CapturedLogs logs;
    App app = App::create({.game_folder = game.folder(), .visibility = Visibility::HIDDEN}).value();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(std::get<MenuScreen>(AppAccess::screen(app)).has_world());
    CHECK(
        std::ranges::contains(warned(logs), std::string("the menu has no sky: DATA\\Gfx\\Gfx0.dir has no cloudl.spr")));
}

TEST_CASE("a match left goes back to a menu over the sky of the run's game folder", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::test::write_button_sounds(game.folder().root());
    Match match =
        Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", game.folder().root(),
                    wh::testing::folder_builtin_schemes(game.folder().root()), wh::controls::default_bindings())
            .value();

    // The run's folder, as --game-dir gives it, over the settings' none.
    App app =
        App::create({.game_folder = game.folder().root(), .visibility = Visibility::HIDDEN, .match = std::move(match)})
            .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    // The theme the menu's sky is of, with its gradient, once the match is
    // shown.
    game.archive(wh::testing::MENU_THEME_LEVEL, wh::testing::menu_level_records());

    press_escape();
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_world());
    CHECK(app.draw().has_value());
    CHECK(warned(logs) == std::vector<std::string>{});
}
