// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_access.hh>
#include <pages/add_team_page.hh>
#include <pages/join_game_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/replays_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/sections_page.hh>
#include <pages/settings_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/update_line.hh>
#include <pages/version_line.hh>
#include <screens/menu_screen.hh>
#include <screens/menu_world.hh>
#include <screens/screen.hh>
#include <screens/screen_request.hh>
#include <screens/stage_place.hh>
#include <screens/stage_view.hh>

#include <wh/app/app.hh>
#include <wh/app/game_files.hh>
#include <wh/app/settings.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/menu/menu_scene.hh>
#include <wh/game/menu/menu_stage.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>

#include <support/captured_logs.hh>
#include <support/menu_scene_files.hh>
#include <support/menu_sound_files.hh>
#include <support/menu_stage_files.hh>
#include <support/offscreen.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using wh::app::App;
using wh::app::MenuScreen;
using wh::app::MenuWorld;
using wh::app::ScreenRequest;
using wh::app::Settings;
using wh::app::StageView;
using wh::app::test::AppAccess;
using wh::assets::Rgb;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::MenuStage;
using wh::match_setup::test::SyntheticGame;
using wh::renderer::ClipRect;
using wh::renderer::gpu::FrameOps;
using wh::rmlui::PageBox;
using wh::rmlui::UI;
using wh::sdl::gpu_available;
using wh::sdl::GpuDevice;
using wh::sdl::Swapchain;
using wh::sdl::Video;
using wh::sdl::Visibility;
using wh::sdl::Window;
using wh::testing::Picture;
using wh::testing::stage_frame_pixels;
using wh::testing::stage_ink;

namespace {

constexpr std::uint32_t SEED = 7;
// The menu's own name for its page.
constexpr std::string_view PAGE = "menu";
// A window a stage fits beside the rows in, a dp a pixel, and one it
// doesn't.
constexpr int WIDE = 1280;
constexpr int TALL = 720;
constexpr int NARROW = 1000;
// What the stage is drawn over, a colour none of its files has.
constexpr SDL_FColor UNDER{.r = 1.0F, .g = 0.0F, .b = 1.0F, .a = 1.0F};
constexpr Rgb UNDER_COLOUR{.red = 255, .green = 0, .blue = 255};
constexpr Rgb REST = stage_ink(wh::testing::STAGE_REST_INK);
constexpr Rgb GRAVE = stage_ink(wh::testing::STAGE_GRAVE_INK);
constexpr Rgb OTHER_GRAVE = stage_ink(wh::testing::STAGE_OTHER_GRAVE_INK);
// How many of the screen's pixels the picture's pixel takes in a WIDE by
// TALL window: three of its sky's, in a room with space for five.
constexpr std::int32_t WIDE_SCALE = 3;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// What the interface draws with.
struct HiddenWindow {
    Video video;
    Window window;
    GpuDevice device;
    Swapchain swapchain;
};

HiddenWindow hidden_window() {
    Video video;
    Window window = must(wh::sdl::create_window("wh-app-core-tests", 320, 200, wh::sdl::WindowState::NORMAL,
                                                wh::sdl::WindowMode::WINDOWED));
    GpuDevice device = must(wh::sdl::create_gpu_device());
    Swapchain swapchain = must(wh::sdl::create_swapchain(device, window));
    return {.video = std::move(video),
            .window = std::move(window),
            .device = std::move(device),
            .swapchain = std::move(swapchain)};
}

// A game folder with the stage's files, and what the app wants of a game
// folder: its primary archive, the menu's sky and its sounds.
struct StageGame {
    StageGame() {
        wh::testing::install_menu_stage_files(game);
        game.archive(wh::testing::MENU_THEME_LEVEL, wh::testing::menu_level_records());
        game.archive(wh::app::GAME_GRAPHICS, {});
        wh::test::write_button_sounds(game.folder().root());
    }

    [[nodiscard]] std::filesystem::path folder() const { return game.folder().root(); }

    [[nodiscard]] StageView view(const HiddenWindow& window) const {
        return must(StageView::create(must(MenuStage::load(game.folder(), SEED)), window.device,
                                      wh::sdl::swapchain_format(window.swapchain)));
    }

    SyntheticGame game;
};

std::size_t count_of(const Picture& picture, Rgb colour, const ClipRect& within) {
    std::size_t count = 0;
    for (std::int32_t y = within.top; y < within.bottom; ++y) {
        for (std::int32_t x = within.left; x < within.right; ++x) {
            const wh::testing::Colour seen = picture.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
            if (seen[0] == colour.red && seen[1] == colour.green && seen[2] == colour.blue) {
                ++count;
            }
        }
    }

    return count;
}

std::size_t count_of(const Picture& picture, Rgb colour) {
    return count_of(picture, colour,
                    {.left = 0,
                     .top = 0,
                     .right = static_cast<std::int32_t>(picture.width),
                     .bottom = static_cast<std::int32_t>(picture.height)});
}

// The pixels the first frame of a stage sprite takes at `scale`.
std::size_t whole(std::int32_t scale) {
    return stage_frame_pixels(0) * static_cast<std::size_t>(scale) * static_cast<std::size_t>(scale);
}

// The pixels of the stage's grave, whichever it picked, in `within`.
std::size_t grave_in(const Picture& picture, const ClipRect& within) {
    return count_of(picture, GRAVE, within) + count_of(picture, OTHER_GRAVE, within);
}

// The menu's screen on its Game page, in its own fonts, after the models the
// app makes for it.
MenuScreen menu_screen(UI& ui) {
    const std::filesystem::path fonts = must(wh::sdl::base_folder()) / "fonts";
    for (const char* file : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
        must(ui.load_font(fonts / file));
    }

    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_replays_model(ui));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    must(wh::app::add_update_model(ui));
    must(wh::app::add_match_setup_model(ui, wh::game::MatchScheme{}));
    must(wh::app::add_saved_teams_model(ui));
    must(wh::app::add_map_editor_model(ui));
    must(wh::app::add_team_editor_model(ui));
    must(wh::app::add_scheme_weapons_model(ui));
    must(wh::app::add_scheme_rules_model(ui));
    must(wh::app::add_join_game_model(ui));
    return must(MenuScreen::create(ui, {.folder = must(wh::sdl::base_folder())}));
}

// A frame of the app's: the page laid out at `width` by `height`, and the
// stage following it.
void frame(MenuScreen& screen, UI& ui, int width, int height = TALL) {
    ui.update({.width = width, .height = height});
    screen.follow_stage(ui);
}

// What the screen draws under its pages, `width` by `height`.
Picture drawn(MenuScreen& screen, const HiddenWindow& window, int width, int height = TALL) {
    return wh::testing::draw_offscreen(
        window.device, window.window, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), UNDER,
        [&](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& texture) {
            REQUIRE(screen.draw(window.device, buffer, texture).has_value());
        });
}

// Where the stage's picture shows in `room`, at `scale` at most.
ClipRect picture_in(const PageBox& room, std::int32_t scale) {
    const wh::app::StagePlace place = wh::app::stage_place(room, scale).value();
    return {.left = place.left,
            .top = place.top,
            .right = place.left + (MenuStage::WIDTH * place.scale),
            .bottom = place.top + (MenuStage::HEIGHT * place.scale)};
}

// What the logs warned, so a check shows it.
std::vector<std::string> warned(const wh::testing::CapturedLogs& logs) {
    std::vector<std::string> texts;
    for (const wh::testing::Logged& warning : logs.warnings()) {
        texts.push_back(warning.text);
    }

    return texts;
}

App hidden_app(const StageGame& game) {
    Settings settings;
    settings.game.folder = game.folder();
    auto app = App::create({.settings = settings, .game_folder = game.folder(), .visibility = Visibility::HIDDEN});
    if (!app) {
        FAIL(app.error());
    }

    return std::move(app).value();
}

}  // namespace

TEST_CASE("the stage's view draws it over what the screen holds, each pixel a square of the screen's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SCALE = 2;
    constexpr ClipRect PLACE{
        .left = 40, .top = 30, .right = 40 + (MenuStage::WIDTH * SCALE), .bottom = 30 + (MenuStage::HEIGHT * SCALE)};
    constexpr std::uint32_t WIDTH = 640;
    constexpr std::uint32_t HEIGHT = 300;
    const wh::testing::CapturedLogs logs;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    StageView view = game.view(window);

    const auto draw = [&](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& texture) {
        REQUIRE(view.draw(buffer, texture, PLACE).has_value());
    };
    const Picture picture = wh::testing::draw_offscreen(window.device, window.window, WIDTH, HEIGHT, UNDER, draw);

    // The grave and the worm, all of each, and all in the place.
    CHECK(count_of(picture, GRAVE) + count_of(picture, OTHER_GRAVE) == whole(SCALE));
    CHECK(grave_in(picture, PLACE) == whole(SCALE));
    CHECK(count_of(picture, REST) == whole(SCALE));
    CHECK(count_of(picture, REST, PLACE) == whole(SCALE));
    CHECK(count_of(picture, wh::testing::STAGE_ROCK, PLACE) > 0);
    // The screen shows around the place, and in it wherever the stage is clear.
    const std::size_t all = static_cast<std::size_t>(WIDTH) * HEIGHT;
    const std::size_t place = static_cast<std::size_t>(MenuStage::WIDTH) * MenuStage::HEIGHT * SCALE * SCALE;
    const std::size_t under_in_place = count_of(picture, UNDER_COLOUR, PLACE);
    CHECK(count_of(picture, UNDER_COLOUR) == all - place + under_in_place);
    CHECK(under_in_place > place / 4);
    CHECK(picture.at(static_cast<std::uint32_t>(PLACE.left), static_cast<std::uint32_t>(PLACE.top)) ==
          wh::testing::Colour{255, 0, 255, 255});

    // A second frame, from the pictures the GPU holds, is the same.
    const Picture again = wh::testing::draw_offscreen(window.device, window.window, WIDTH, HEIGHT, UNDER, draw);
    CHECK(again.pixels == picture.pixels);
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE(
    "the stage's view of a stage on the CPU shows it as the GPU does, over what the screen holds, and "
    "switched there and back",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SCALE = 2;
    constexpr ClipRect PLACE{
        .left = 40, .top = 30, .right = 40 + (MenuStage::WIDTH * SCALE), .bottom = 30 + (MenuStage::HEIGHT * SCALE)};
    constexpr std::uint32_t WIDTH = 640;
    constexpr std::uint32_t HEIGHT = 300;
    const wh::testing::CapturedLogs logs;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    StageView on_gpu = game.view(window);
    // Set to the CPU before its view is made, it gets a picture for the CPU.
    MenuStage stage = must(MenuStage::load(game.game.folder(), SEED));
    stage.set_backend(DrawBackend::CPU);
    StageView on_cpu =
        must(StageView::create(std::move(stage), window.device, wh::sdl::swapchain_format(window.swapchain)));
    const auto drawn = [&](StageView& view) {
        return wh::testing::draw_offscreen(
            window.device, window.window, WIDTH, HEIGHT, UNDER,
            [&](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& texture) {
                REQUIRE(view.draw(buffer, texture, PLACE).has_value());
            });
    };

    const Picture picture = drawn(on_gpu);
    CHECK(drawn(on_cpu).pixels == picture.pixels);
    CHECK(count_of(picture, REST, PLACE) == whole(SCALE));
    CHECK(count_of(picture, UNDER_COLOUR, PLACE) > 0);

    // Back on the GPU, which holds none of the stage's pictures yet.
    REQUIRE(on_cpu.set_backend(window.device, DrawBackend::SDL));
    CHECK(drawn(on_cpu).pixels == picture.pixels);

    // And a view the GPU drew switched to the CPU.
    REQUIRE(on_gpu.set_backend(window.device, DrawBackend::CPU));
    CHECK(drawn(on_gpu).pixels == picture.pixels);
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the stage's view draws nothing on a screen without a texture", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    StageView view = game.view(window);
    auto commands = must(wh::sdl::CommandBuffer::acquire(window.device));
    CHECK(view.draw(commands, {.texture = nullptr, .width = 0, .height = 0},
                    {.left = 0, .top = 0, .right = MenuStage::WIDTH, .bottom = MenuStage::HEIGHT})
              .has_value());
    CHECK(commands.submit().has_value());
}

TEST_CASE("a frame of the stage's that never reached the GPU fails the next draw, and the one after draws", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 0, .top = 0, .right = MenuStage::WIDTH, .bottom = MenuStage::HEIGHT};
    const StageGame game;
    const HiddenWindow window = hidden_window();
    StageView view = game.view(window);
    // The stage takes the GPU to hold the pictures this frame carried.
    const wh::game::MenuFrame lost = view.stage().frame();
    CHECK_FALSE(std::get<FrameOps>(lost.drawn).textures.empty());

    std::vector<std::string> failed;
    const auto draw = [&](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& texture) {
        if (const auto drawn = view.draw(buffer, texture, PLACE); !drawn) {
            failed.push_back(drawn.error());
        }
    };
    const Picture without =
        wh::testing::draw_offscreen(window.device, window.window, MenuStage::WIDTH, MenuStage::HEIGHT, UNDER, draw);
    CHECK(failed == std::vector<std::string>{"an op reads a texture the GPU does not hold"});
    CHECK(count_of(without, REST) == 0);

    // The view had the stage forget them, so the next frame carries each again.
    const Picture with =
        wh::testing::draw_offscreen(window.device, window.window, MenuStage::WIDTH, MenuStage::HEIGHT, UNDER, draw);
    CHECK(failed.size() == 1);
    CHECK(count_of(with, REST) == whole(1));
}

TEST_CASE("the Game page keeps its rows left of a stage, which the screen draws in the middle of its room", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    CHECK_FALSE(screen.has_stage());
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    const PageBox alone = ui.box(PAGE, "kinds").value();
    CHECK(count_of(drawn(screen, window, WIDE), UNDER_COLOUR) == static_cast<std::size_t>(WIDE) * TALL);

    screen.show_stage(game.view(window), ui);
    CHECK(screen.has_stage());
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});

    // The rows end before the room the page keeps for the stage.
    const PageBox rows = ui.box(PAGE, "kinds").value();
    const PageBox room = ui.box(PAGE, "stage").value();
    CHECK(rows.left == alone.left);
    CHECK(rows.width < alone.width);
    CHECK(rows.left + rows.width < room.left);

    // The picture is three pixels a pixel there, three of the sky's one, in
    // the room's middle, with the grave and the worm whole in it.
    REQUIRE(wh::app::most_stage_scale(WIDE, TALL) == WIDE_SCALE);
    REQUIRE(wh::app::stage_place(room, WIDE_SCALE + 1).value().scale > WIDE_SCALE);
    const ClipRect place = picture_in(room, WIDE_SCALE);
    CHECK(place.left - room.left == (room.width - (MenuStage::WIDTH * WIDE_SCALE)) / 2);
    CHECK(place.top - room.top == (room.height - (MenuStage::HEIGHT * WIDE_SCALE)) / 2);
    const Picture picture = drawn(screen, window, WIDE);
    CHECK(count_of(picture, REST) == whole(WIDE_SCALE));
    CHECK(count_of(picture, REST, place) == whole(WIDE_SCALE));
    CHECK(grave_in(picture, place) == whole(WIDE_SCALE));
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("a menu screen switched to the CPU draws its sky and its stage as the GPU did, and back", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    screen.show_world(must(MenuWorld::create(game.folder(), window.device, wh::sdl::swapchain_format(window.swapchain),
                                             {.width = WIDE, .height = TALL}, DrawBackend::SDL)));
    screen.show_stage(game.view(window), ui);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    const Picture on_gpu = drawn(screen, window, WIDE);
    REQUIRE(count_of(on_gpu, REST) == whole(WIDE_SCALE));

    REQUIRE(screen.set_backend(window.device, DrawBackend::CPU));
    CHECK(drawn(screen, window, WIDE).pixels == on_gpu.pixels);
    REQUIRE(screen.set_backend(window.device, DrawBackend::SDL));
    CHECK(drawn(screen, window, WIDE).pixels == on_gpu.pixels);
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("the stage's pixel is three of the sky's on a larger screen, and fewer in a room with less", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A screen whose sky is two pixels a pixel, with a room for seven; and
    // one whose sky is one, with a room for two.
    constexpr int LARGE_WIDTH = 1920;
    constexpr int LARGE_HEIGHT = 1080;
    constexpr std::int32_t LARGE_SCALE = 6;
    constexpr int LOW = 500;
    constexpr std::int32_t LOW_SCALE = 2;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    screen.show_stage(game.view(window), ui);

    frame(screen, ui, LARGE_WIDTH, LARGE_HEIGHT);
    frame(screen, ui, LARGE_WIDTH, LARGE_HEIGHT);
    const PageBox large = ui.box(PAGE, "stage").value();
    REQUIRE(wh::app::stage_place(large, LARGE_SCALE + 1).value().scale > LARGE_SCALE);
    const Picture on_large = drawn(screen, window, LARGE_WIDTH, LARGE_HEIGHT);
    CHECK(count_of(on_large, REST) == whole(LARGE_SCALE));
    CHECK(count_of(on_large, REST, picture_in(large, LARGE_SCALE)) == whole(LARGE_SCALE));

    frame(screen, ui, WIDE, LOW);
    frame(screen, ui, WIDE, LOW);
    const PageBox low = ui.box(PAGE, "stage").value();
    REQUIRE(wh::app::stage_place(low, WIDE_SCALE).value().scale == LOW_SCALE);
    const Picture on_low = drawn(screen, window, WIDE, LOW);
    CHECK(count_of(on_low, REST) == whole(LOW_SCALE));
    CHECK(count_of(on_low, REST, picture_in(low, LOW_SCALE)) == whole(LOW_SCALE));
}

TEST_CASE("a window too narrow for a stage beside the rows shows none, and the rows keep the page's width", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    frame(screen, ui, NARROW);
    ui.update({.width = NARROW, .height = TALL});
    const PageBox alone = ui.box(PAGE, "kinds").value();

    screen.show_stage(game.view(window), ui);
    frame(screen, ui, NARROW);
    ui.update({.width = NARROW, .height = TALL});
    CHECK(screen.has_stage());
    CHECK_FALSE(ui.box(PAGE, "stage"));
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, NARROW), REST) == 0);

    // Wide again, the rows keep to the left from the first frame; then the
    // stage is back, and narrow again, gone.
    frame(screen, ui, WIDE);
    const PageBox beside = ui.box(PAGE, "kinds").value();
    CHECK(beside.left + beside.width < ui.box(PAGE, "stage").value().left);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") == beside);
    CHECK(count_of(drawn(screen, window, WIDE), REST) > 0);
    frame(screen, ui, NARROW);
    frame(screen, ui, NARROW);
    ui.update({.width = NARROW, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, NARROW), REST) == 0);
}

TEST_CASE("a window wide enough but too short for a stage shows none, and the rows keep the page's width", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The room is 264 dp lower than the window, and the picture needs twice
    // its 88 rows.
    constexpr int SHORT = 420;
    constexpr std::int32_t LEAST_SCALE = 2;
    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    frame(screen, ui, WIDE, SHORT);
    ui.update({.width = WIDE, .height = SHORT});
    const PageBox alone = ui.box(PAGE, "kinds").value();

    screen.show_stage(game.view(window), ui);
    frame(screen, ui, WIDE, SHORT);
    frame(screen, ui, WIDE, SHORT);
    ui.update({.width = WIDE, .height = SHORT});
    const PageBox room = ui.box(PAGE, "stage").value();
    CHECK(room.width >= MenuStage::WIDTH * LEAST_SCALE);
    CHECK(room.height < MenuStage::HEIGHT * LEAST_SCALE);
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, WIDE, SHORT), REST) == 0);

    // Tall again, the stage is back with the rows left of it, and short
    // again, gone.
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    const PageBox rows = ui.box(PAGE, "kinds").value();
    CHECK(rows.left + rows.width < ui.box(PAGE, "stage").value().left);
    CHECK(count_of(drawn(screen, window, WIDE), REST) > 0);
    frame(screen, ui, WIDE, SHORT);
    frame(screen, ui, WIDE, SHORT);
    ui.update({.width = WIDE, .height = SHORT});
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, WIDE, SHORT), REST) == 0);
}

TEST_CASE("a new menu's rows keep left of the stage's room from its first frame", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    screen.show_stage(game.view(window), ui);
    // As the app does: the stage follows the page, then the page is laid out
    // and drawn. The page has no room for it before its first layout at the
    // window's size.
    screen.follow_stage(ui);
    ui.update({.width = WIDE, .height = TALL});
    const PageBox rows = ui.box(PAGE, "kinds").value();
    CHECK(rows.left + rows.width < ui.box(PAGE, "stage").value().left);
    CHECK(count_of(drawn(screen, window, WIDE), REST) == 0);

    // The frame after, the stage is in its room, and the rows where they were.
    screen.follow_stage(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") == rows);
    CHECK(count_of(drawn(screen, window, WIDE), REST) == whole(WIDE_SCALE));
}

TEST_CASE("a stage that fails to draw leaves the menu, with a warning, and the rows take the page's width", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    const PageBox alone = ui.box(PAGE, "kinds").value();

    // A frame of the stage's that never reaches the GPU: its next reads
    // pictures the GPU doesn't hold.
    StageView view = game.view(window);
    CHECK_FALSE(std::get<FrameOps>(view.stage().frame().drawn).textures.empty());
    screen.show_stage(std::move(view), ui);
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") != alone);

    const wh::testing::CapturedLogs logs;
    CHECK(count_of(drawn(screen, window, WIDE), REST) == 0);
    CHECK(warned(logs) ==
          std::vector<std::string>{"the menu's stage stops: an op reads a texture the GPU does not hold"});
    CHECK_FALSE(screen.has_stage());

    // The page follows: the rows as without a stage.
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, WIDE), UNDER_COLOUR) == static_cast<std::size_t>(WIDE) * TALL);
    CHECK(warned(logs).size() == 1);
}

TEST_CASE("the stage's worm makes something of the control the focus lights on the Game page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    struct Lit {
        std::string_view id;
        std::uint8_t ink;
    };

    // Local Game has the focus as the page opens, so it comes after another.
    const std::vector<Lit> controls{{.id = "play-face", .ink = wh::testing::STAGE_JOY_INK},
                                    {.id = "kind-local", .ink = wh::testing::STAGE_DRAW_INK},
                                    {.id = "kind-wormnet", .ink = wh::testing::STAGE_RADIO_INK},
                                    {.id = "kind-steam", .ink = wh::testing::STAGE_LOOK_INK},
                                    {.id = "edit-teams", .ink = wh::testing::STAGE_SALUTE_INK}};
    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    screen.show_stage(game.view(window), ui);
    std::uint64_t now_ms = 0;
    screen.advance(now_ms);
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);

    for (const Lit& lit : controls) {
        CAPTURE(lit.id);
        REQUIRE(MenuScreen::focus(ui, lit.id));
        frame(screen, ui, WIDE);
        now_ms += FrameClock::FRAME_MS;
        screen.advance(now_ms);
        CHECK(count_of(drawn(screen, window, WIDE), stage_ink(lit.ink)) > 0);
    }
}

TEST_CASE("off the Game page the stage isn't drawn", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    screen.show_stage(game.view(window), ui);
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);
    CHECK(count_of(drawn(screen, window, WIDE), REST) > 0);

    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    frame(screen, ui, WIDE);
    screen.advance(0);
    CHECK(count_of(drawn(screen, window, WIDE), UNDER_COLOUR) == static_cast<std::size_t>(WIDE) * TALL);

    // And back on it, it is where it was.
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);
    CHECK(count_of(drawn(screen, window, WIDE), REST) > 0);
}

TEST_CASE("a menu whose stage is taken away gives the rows the page's width again", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = menu_screen(ui);
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    const PageBox alone = ui.box(PAGE, "kinds").value();
    screen.show_stage(game.view(window), ui);
    frame(screen, ui, WIDE);
    frame(screen, ui, WIDE);
    CHECK(ui.box(PAGE, "kinds") != alone);

    screen.show_stage(std::nullopt, ui);
    CHECK_FALSE(screen.has_stage());
    frame(screen, ui, WIDE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box(PAGE, "kinds") == alone);
    CHECK(count_of(drawn(screen, window, WIDE), REST) == 0);
}

TEST_CASE("the app's menu has a stage from the game folder's files", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const StageGame game;
    App app = hidden_app(game);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_stage());

    app.advance(0);
    CHECK(app.draw().has_value());
    app.advance(FrameClock::FRAME_MS);
    CHECK(app.draw().has_value());
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_stage());
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("without the game's files the menu has no stage, and no warning says so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    App bare = App::create({.visibility = Visibility::HIDDEN}).value();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(bare)));
    CHECK_FALSE(std::get<MenuScreen>(AppAccess::screen(bare)).has_stage());
    CHECK(warned(logs) == std::vector<std::string>{});
}

TEST_CASE("a game folder whose stage doesn't load leaves the menu without one, with a warning", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const StageGame game;
    game.game.archive(wh::testing::STAGE_THEME_LEVEL, {});
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(std::get<MenuScreen>(AppAccess::screen(app)).has_stage());
    CHECK(std::ranges::contains(
        warned(logs), std::string("the menu has no stage: DATA\\Level\\-Farm\\Level.dir has no text.img that reads")));
    CHECK(app.draw().has_value());
}
