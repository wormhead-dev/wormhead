// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/toast.hh>

#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>

#include <support/captured_logs.hh>
#include <support/offscreen.hh>
#include <support/shown_words.hh>
#include <support/temp_folder.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

using wh::app::Toast;
using wh::rmlui::PageLayer;
using wh::rmlui::UI;
using wh::rmlui::test::shown_words;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr std::uint64_t START_MS = 1000;

Toast::Words words(std::string_view name) {
    return {.heading = "This replay doesn't play", .name = std::string(name), .reason = "Its file doesn't open"};
}

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// An interface on a hidden window, with the toast's model.
struct ToastUI {
    ToastUI()
        : window(must(wh::sdl::create_window("wh-app-core-tests", WIDTH, HEIGHT, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain))) {
        const std::filesystem::path fonts = must(wh::sdl::base_folder()) / "fonts";
        for (const char* face : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf"}) {
            if (const auto loaded = ui.load_font(fonts / face); !loaded) {
                FAIL(loaded.error());
            }
        }

        if (const auto added = Toast::add_model(ui); !added) {
            FAIL(added.error());
        }
    }

    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
};

std::filesystem::path toast_page() { return must(wh::sdl::base_folder()) / "pages" / "toast.rml"; }

// The toast's page in `folder` with its look, but that its fade is over in a
// few milliseconds.
std::filesystem::path quickly_faded_page(const std::filesystem::path& folder) {
    constexpr std::string_view FADE = "animation: 4s ";
    const std::filesystem::path pages = toast_page().parent_path();
    for (const char* file : {"toast.rml", "base.rcss"}) {
        std::filesystem::copy_file(pages / file, folder / file);
    }

    std::ifstream look(pages / "toast.rcss", std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(look), std::istreambuf_iterator<char>()};
    const std::size_t at = text.find(FADE);
    REQUIRE(at != std::string::npos);
    text.replace(at, FADE.size(), "animation: 0.01s ");
    std::ofstream(folder / "toast.rcss", std::ios::binary) << text;
    return folder / "toast.rml";
}

// Whether the pages, as they are now, draw anything.
bool draws_something(ToastUI& shown) {
    constexpr SDL_FColor BLACK{.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 1.0F};
    const wh::testing::Picture picture =
        wh::testing::draw_offscreen(shown.device, shown.window, WIDTH, HEIGHT, BLACK,
                                    [&shown](const auto& buffer, const auto& frame) { shown.ui.draw(buffer, frame); });
    return std::ranges::any_of(picture.pixels, [](const wh::testing::Colour& pixel) {
        return pixel.at(0) != 0 || pixel.at(1) != 0 || pixel.at(2) != 0;
    });
}

}  // namespace

TEST_CASE("a toast shows over the pages, keeps no input, and goes when its time is up", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    ToastUI shown;
    Toast toast(toast_page());
    toast.show(shown.ui, words("a"));
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(toast.shown());
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    CHECK_FALSE(shown.ui.holds_input());

    // Its time starts on the app's first moment after it.
    toast.follow(shown.ui, START_MS);
    toast.follow(shown.ui, START_MS + Toast::SHOWN_MS - 1);
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    toast.follow(shown.ui, START_MS + Toast::SHOWN_MS);
    CHECK_FALSE(toast.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(logs.warnings().empty());
}

TEST_CASE("a toast shown again stays its whole time from then", "[app]") {
    constexpr std::uint64_t AGAIN_MS = START_MS + 3000;

    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    Toast toast(toast_page());
    toast.show(shown.ui, words("a"));
    toast.follow(shown.ui, START_MS);
    toast.show(shown.ui, words("b"));
    toast.follow(shown.ui, AGAIN_MS);
    toast.follow(shown.ui, AGAIN_MS + Toast::SHOWN_MS - 1);
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    toast.follow(shown.ui, AGAIN_MS + Toast::SHOWN_MS);
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
}

TEST_CASE("a toast shown again with the same words keeps its time, and shows again once it went", "[app]") {
    constexpr std::uint64_t AGAIN_MS = START_MS + 3000;
    constexpr std::uint64_t LATER_MS = START_MS + Toast::SHOWN_MS + 500;

    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    Toast toast(toast_page());
    toast.show(shown.ui, words("a"));
    toast.follow(shown.ui, START_MS);
    // A key held on the row asks again and again: the toast goes on its time.
    toast.show(shown.ui, words("a"));
    toast.follow(shown.ui, AGAIN_MS);
    toast.follow(shown.ui, START_MS + Toast::SHOWN_MS);
    CHECK_FALSE(toast.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));

    // Asked again after it went, it shows its whole time again.
    toast.show(shown.ui, words("a"));
    CHECK(toast.shown());
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    toast.follow(shown.ui, LATER_MS);
    toast.follow(shown.ui, LATER_MS + Toast::SHOWN_MS - 1);
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
}

TEST_CASE("toasts that wait for each other show in turn, each its whole time", "[app]") {
    constexpr std::uint64_t SECOND_MS = START_MS + Toast::SHOWN_MS;
    constexpr std::uint64_t THIRD_MS = SECOND_MS + Toast::SHOWN_MS;

    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    Toast toast(toast_page());
    const auto said = [&]() -> std::string {
        shown.ui.update({.width = WIDTH, .height = HEIGHT});
        return toast.shown() ? shown_words(shown.ui, "toast", "toast-name").value_or(std::string()) : std::string();
    };
    toast.show_next(words("a"));
    CHECK_FALSE(toast.shown());
    toast.follow(shown.ui, START_MS);
    CHECK(said() == "a");
    // What is shown or waits already isn't said twice.
    toast.show_next(words("a"));
    toast.show_next(words("b"));
    toast.show_next(words("c"));
    toast.show_next(words("b"));
    toast.follow(shown.ui, SECOND_MS - 1);
    CHECK(said() == "a");
    toast.follow(shown.ui, SECOND_MS);
    CHECK(said() == "b");
    toast.follow(shown.ui, THIRD_MS - 1);
    CHECK(said() == "b");
    toast.follow(shown.ui, THIRD_MS);
    CHECK(said() == "c");
    toast.follow(shown.ui, THIRD_MS + Toast::SHOWN_MS);
    CHECK_FALSE(toast.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
}

TEST_CASE("a toast shown at once takes the place of the one shown, and those that wait come after it", "[app]") {
    constexpr std::uint64_t AT_ONCE_MS = START_MS + 1000;

    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    Toast toast(toast_page());
    const auto said = [&] {
        shown.ui.update({.width = WIDTH, .height = HEIGHT});
        return shown_words(shown.ui, "toast", "toast-name");
    };
    toast.show_next(words("a"));
    toast.show_next(words("b"));
    toast.follow(shown.ui, START_MS);
    CHECK(said() == "a");
    toast.show(shown.ui, words("now"));
    toast.follow(shown.ui, AT_ONCE_MS);
    CHECK(said() == "now");
    toast.follow(shown.ui, AT_ONCE_MS + Toast::SHOWN_MS);
    CHECK(said() == "b");
}

TEST_CASE("a toast held out of sight shows for the rest of its time once it is followed again", "[app]") {
    constexpr std::uint64_t SEEN_MS = 1000;
    constexpr std::uint64_t HELD_MS = START_MS + SEEN_MS;
    constexpr std::uint64_t BACK_MS = HELD_MS + 60'000;
    constexpr std::uint64_t GOES_MS = BACK_MS + Toast::SHOWN_MS - SEEN_MS;

    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    Toast toast(toast_page());
    toast.show(shown.ui, words("a"));
    toast.follow(shown.ui, START_MS);
    toast.hold(HELD_MS);
    toast.hold(BACK_MS - 1);

    SECTION("it goes once it was seen for its whole time") {
        toast.follow(shown.ui, BACK_MS);
        toast.follow(shown.ui, GOES_MS - 1);
        CHECK(toast.shown());
        toast.follow(shown.ui, GOES_MS);
        CHECK_FALSE(toast.shown());
    }
    SECTION("held again, it keeps what is left then") {
        toast.follow(shown.ui, BACK_MS);
        toast.hold(BACK_MS + SEEN_MS);
        toast.follow(shown.ui, 2 * BACK_MS);
        toast.follow(shown.ui, 2 * BACK_MS + Toast::SHOWN_MS - 2 * SEEN_MS - 1);
        CHECK(toast.shown());
        toast.follow(shown.ui, 2 * BACK_MS + Toast::SHOWN_MS - 2 * SEEN_MS);
        CHECK_FALSE(toast.shown());
    }
    SECTION("one that takes its place meanwhile has its whole time") {
        toast.show(shown.ui, words("b"));
        toast.hold(BACK_MS - 1);
        toast.follow(shown.ui, BACK_MS);
        toast.follow(shown.ui, BACK_MS + Toast::SHOWN_MS - 1);
        CHECK(toast.shown());
        toast.follow(shown.ui, BACK_MS + Toast::SHOWN_MS);
        CHECK_FALSE(toast.shown());
    }
}

TEST_CASE("a toast whose fade is over before its time stays out of sight", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ToastUI shown;
    const auto update = [&shown] { shown.ui.update({.width = WIDTH, .height = HEIGHT}); };
    SECTION("while it fades it is seen") {
        Toast toast(toast_page());
        toast.show(shown.ui, words("a"));
        CHECK(wh::test::until([&] {
            update();
            return draws_something(shown);
        }));
    }
    SECTION("once it has faded it is not") {
        constexpr auto WELL_FADED = std::chrono::milliseconds(50);
        const wh::testing::TempFolder folder("wormhead-toast");
        Toast toast(quickly_faded_page(folder.root()));
        toast.show(shown.ui, words("a"));
        const auto started = std::chrono::steady_clock::now();
        REQUIRE(wh::test::until([&] {
            update();
            return std::chrono::steady_clock::now() - started > WELL_FADED;
        }));
        update();
        CHECK(toast.shown());
        CHECK(shown.ui.shows(PageLayer::OVERLAY));
        CHECK_FALSE(draws_something(shown));
    }
}

TEST_CASE("a toast whose page doesn't open isn't shown, and says why", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    ToastUI shown;
    Toast toast(must(wh::sdl::base_folder()) / "pages" / "no-such-toast.rml");
    toast.show(shown.ui, words("a"));
    CHECK_FALSE(toast.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    toast.follow(shown.ui, START_MS);
    CHECK_FALSE(toast.shown());
    const auto warnings = logs.warnings();
    REQUIRE_FALSE(warnings.empty());
    CHECK(warnings.back().text.starts_with("the toast doesn't show: "));
}
