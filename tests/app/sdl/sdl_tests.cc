// SPDX-License-Identifier: GPL-3.0-or-later
#include <country_platform.hh>
#include <screens/screen_names.hh>
#include <window/window_place.hh>

#include <wh/sdl/app_metadata.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/country.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/input/events.hh>
#include <wh/sdl/input/gamepads.hh>
#include <wh/sdl/input/text.hh>
#include <wh/sdl/input/text_input.hh>
#include <wh/sdl/random.hh>
#include <wh/sdl/screens/screens.hh>
#include <wh/sdl/window/cursor.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>

#include <support/temp_folder.hh>
#include <support/unique_name.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using wh::sdl::base_folder;
using wh::sdl::begin_clear_pass;
using wh::sdl::Caret;
using wh::sdl::centred_place;
using wh::sdl::code_points;
using wh::sdl::CommandBuffer;
using wh::sdl::create_cursor;
using wh::sdl::create_gpu_device;
using wh::sdl::create_swapchain;
using wh::sdl::create_window;
using wh::sdl::Cursor;
using wh::sdl::CursorShape;
using wh::sdl::distinct_screen_names;
using wh::sdl::Gamepads;
using wh::sdl::gpu_available;
using wh::sdl::gpu_driver;
using wh::sdl::gpu_drivers;
using wh::sdl::GpuDevice;
using wh::sdl::has_keyboard_focus;
using wh::sdl::hide_window;
using wh::sdl::hold_mouse;
using wh::sdl::home_folder;
using wh::sdl::is_minimized;
using wh::sdl::KeyChanged;
using wh::sdl::Modifiers;
using wh::sdl::MouseButtonChanged;
using wh::sdl::MouseLeft;
using wh::sdl::MouseMoved;
using wh::sdl::MouseWheel;
using wh::sdl::move_to_screen;
using wh::sdl::pixel_size;
using wh::sdl::PixelSize;
using wh::sdl::poll_event;
using wh::sdl::Quit;
using wh::sdl::refresh_rate;
using wh::sdl::saved_screen_place;
using wh::sdl::screen_names;
using wh::sdl::ScreensChanged;
using wh::sdl::set_cursor;
using wh::sdl::set_text_input_caret;
using wh::sdl::set_vsync;
using wh::sdl::set_window_mode;
using wh::sdl::show_window;
using wh::sdl::sleep_until_ns;
using wh::sdl::start_text_input;
using wh::sdl::stop_text_input;
using wh::sdl::Swapchain;
using wh::sdl::swapchain_format;
using wh::sdl::SwapchainTexture;
using wh::sdl::text_input_active;
using wh::sdl::TextTyped;
using wh::sdl::ticks;
using wh::sdl::ticks_ns;
using wh::sdl::user_folder;
using wh::sdl::version;
using wh::sdl::Video;
using wh::sdl::video_driver;
using wh::sdl::wait_event;
using wh::sdl::Window;
using wh::sdl::window_screen;
using wh::sdl::WindowCloseRequested;
using wh::sdl::WindowEnteredFullscreen;
using wh::sdl::WindowFocusGained;
using wh::sdl::WindowFocusLost;
using wh::sdl::WindowLeftFullscreen;
using wh::sdl::WindowMaximized;
using wh::sdl::WindowMode;
using wh::sdl::WindowResized;
using wh::sdl::WindowRestored;
using wh::sdl::WindowState;

namespace {

constexpr SDL_FColor CLEAR_COLOUR = {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 1.0F};
// z and U+0142, the Polish l with a stroke.
constexpr const char* TYPED = "z\xC5\x82";
// An app's event that SDL doesn't model and nothing registers: SDL hands
// registered types out from SDL_EVENT_USER up.
constexpr auto UNKNOWN_APP_EVENT = static_cast<SDL_EventType>(SDL_EVENT_LAST - 1);

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

struct Screen {
    Video video;
    Window window;
    GpuDevice device;
    Swapchain swapchain;
};

Screen hidden_screen() {
    Video video;
    Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    GpuDevice device = must(create_gpu_device());
    Swapchain swapchain = must(create_swapchain(device, window));
    return {.video = std::move(video),
            .window = std::move(window),
            .device = std::move(device),
            .swapchain = std::move(swapchain)};
}

void draw_frame(const Screen& screen) {
    CommandBuffer buffer = must(CommandBuffer::acquire(screen.device));
    const SwapchainTexture texture = must(buffer.acquire_swapchain_texture(screen.swapchain));
    if (texture.texture != nullptr) {
        must(begin_clear_pass(buffer, texture, CLEAR_COLOUR));
    }

    must(buffer.submit());
}

void push(SDL_EventType type) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(type);
    REQUIRE(SDL_PushEvent(&event));
}

void push_resized(int width, int height) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_WINDOW_RESIZED);
    event.window.data1 = width;
    event.window.data2 = height;
    REQUIRE(SDL_PushEvent(&event));
}

void push_key(SDL_EventType type, SDL_Scancode scancode, SDL_Keycode keycode, SDL_Keymod held, bool repeat) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(type);
    event.key.scancode = scancode;
    event.key.key = keycode;
    event.key.mod = held;
    event.key.down = type == SDL_EVENT_KEY_DOWN;
    event.key.repeat = repeat;
    REQUIRE(SDL_PushEvent(&event));
}

void push_button(SDL_EventType type, Uint8 button, SDL_WindowID window, float x, float y) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(type);
    event.button.windowID = window;
    event.button.button = button;
    event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.x = x;
    event.button.y = y;
    REQUIRE(SDL_PushEvent(&event));
}

void push_motion(SDL_WindowID window, float x, float y, float dx, float dy) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_MOUSE_MOTION);
    event.motion.windowID = window;
    event.motion.x = x;
    event.motion.y = y;
    event.motion.xrel = dx;
    event.motion.yrel = dy;
    REQUIRE(SDL_PushEvent(&event));
}

void push_wheel(float y, Sint32 notches_y) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_MOUSE_WHEEL);
    event.wheel.y = y;
    event.wheel.integer_y = notches_y;
    REQUIRE(SDL_PushEvent(&event));
}

void push_text(const char* text) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_TEXT_INPUT);
    event.text.text = text;
    REQUIRE(SDL_PushEvent(&event));
}

}  // namespace

TEST_CASE("a video holds the subsystem until its last owner goes", "[sdl]") {
    {
        Video video;
        if (!video.held()) {
            SKIP("no video driver");
        }

        const Video moved(std::move(video));
        CHECK(moved.held());
        CHECK(SDL_WasInit(SDL_INIT_VIDEO) == SDL_INIT_VIDEO);
    }

    CHECK(SDL_WasInit(SDL_INIT_VIDEO) == 0);
}

TEST_CASE("the app's time never goes back", "[sdl]") {
    const std::uint64_t first = ticks();
    CHECK(ticks() >= first);
    const std::uint64_t first_ns = ticks_ns();
    CHECK(ticks_ns() >= first_ns);
}

TEST_CASE("a sleep until a time lasts until then, and one until a time gone by doesn't", "[sdl]") {
    constexpr std::uint64_t A_MILLISECOND_NS = 1'000'000;
    const std::uint64_t until = ticks_ns() + A_MILLISECOND_NS;
    sleep_until_ns(until);
    CHECK(ticks_ns() >= until);
    sleep_until_ns(0);
}

TEST_CASE("today is a day of the calendar", "[sdl]") {
    constexpr std::int32_t MONTHS = 12;
    constexpr std::int32_t LONGEST_MONTH = 31;
    const std::optional<wh::sdl::CalendarDay> read = wh::sdl::local_day();
    REQUIRE(read.has_value());
    const wh::sdl::CalendarDay today = read.value();
    CHECK(today.month >= 1);
    CHECK(today.month <= MONTHS);
    CHECK(today.day >= 1);
    CHECK(today.day <= LONGEST_MONTH);
}

TEST_CASE("now in UTC is the system clock's seconds since 1970", "[sdl]") {
    const auto seconds_now = [] {
        return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()).time_since_epoch().count();
    };
    const std::int64_t before = seconds_now();
    const std::optional<std::int64_t> read = wh::sdl::utc_seconds();
    const std::int64_t after = seconds_now();
    REQUIRE(read.has_value());
    CHECK(read.value() >= before);
    CHECK(read.value() <= after);
}

TEST_CASE("a file's write time is a Windows FILETIME, and a folder or a missing file has none", "[sdl]") {
    // Noon on 1 January 2020 as a FILETIME: the Unix epoch at
    // 116444736000000000, then 1577880000 seconds of 10000000 steps.
    constexpr std::uint64_t NOON_1_JANUARY_2020 = 132'223'536'000'000'000ULL;
    // A second's slack, for file systems that keep coarse times.
    constexpr std::uint64_t ONE_SECOND = 10'000'000ULL;
    const wh::testing::TempFolder folder("wormhead-sdl-tests");
    const std::filesystem::path file = folder.root() / "Island.LEV";
    std::ofstream(file, std::ios::binary) << "map";
    const auto noon = std::chrono::sys_days{std::chrono::year{2020} / 1 / 1} + std::chrono::hours{12};
    // From the system clock to the files' clock by their two nows: MSVC's
    // file_clock has no from_sys, and libc++ has no clock_cast.
    const auto file_now = std::chrono::file_clock::now();
    const auto system_now = std::chrono::system_clock::now();
    std::filesystem::last_write_time(
        file, file_now + std::chrono::duration_cast<std::filesystem::file_time_type::duration>(noon - system_now));
    const std::optional<std::uint64_t> written = wh::sdl::file_write_time(file);
    REQUIRE(written.has_value());
    CHECK(written.value() + ONE_SECOND > NOON_1_JANUARY_2020);
    CHECK(written.value() < NOON_1_JANUARY_2020 + ONE_SECOND);
    CHECK_FALSE(wh::sdl::file_write_time(folder.root()).has_value());
    CHECK_FALSE(wh::sdl::file_write_time(folder.root() / "Gone.LEV").has_value());
}

TEST_CASE("random bits differ from draw to draw", "[sdl]") {
    // 32 bits drawn eight times are never all the same but by a fault.
    constexpr int DRAWS = 8;
    const std::uint32_t first = wh::sdl::random_bits();
    bool other = false;
    for (int draw = 0; draw < DRAWS; ++draw) {
        other = other || wh::sdl::random_bits() != first;
    }

    CHECK(other);
}

TEST_CASE("SDL names its version", "[sdl]") { CHECK(version().starts_with("3.")); }

TEST_CASE("SDL keeps the app's name and version", "[sdl]") {
    REQUIRE(wh::sdl::set_app_metadata("WORMHEAD", "1.2.3 (1a2b3c4d5e6f)").has_value());
    CHECK(std::string_view(SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING)) == "WORMHEAD");
    CHECK(std::string_view(SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_VERSION_STRING)) == "1.2.3 (1a2b3c4d5e6f)");
}

TEST_CASE("SDL names the video driver a video holds", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    CHECK_FALSE(video_driver().empty());
}

TEST_CASE("the user folder for an organisation and a name is made", "[sdl]") {
    // An organisation of the run's own, so runs side by side don't remove
    // each other's folders.
    const std::string named = wh::testing::unique_name("wormhead-tests");
    const std::filesystem::path folder = must(user_folder(named.c_str(), "folder"));
    const std::filesystem::path organisation = folder.parent_path();
    CHECK(folder.filename() == "folder");
    CHECK(organisation.filename() == named);
    CHECK(std::filesystem::is_directory(folder));

    // Only the empty folders this test made go.
    std::error_code error;
    CHECK(std::filesystem::remove(folder, error));
    CHECK(std::filesystem::remove(organisation, error));
}

TEST_CASE("the base folder is the running executable's", "[sdl]") {
    const std::filesystem::path folder = must(base_folder());
    CHECK((std::filesystem::exists(folder / "wh-app-sdl-tests.exe") ||
           std::filesystem::exists(folder / "wh-app-sdl-tests")));
}

TEST_CASE("the home folder is a folder", "[sdl]") {
    const std::filesystem::path folder = must(home_folder());
    CHECK_FALSE(folder.empty());
    CHECK(std::filesystem::is_directory(folder));
}

TEST_CASE("a window opens at its size, maximized or not", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    constexpr int WIDTH = 320;
    constexpr int HEIGHT = 200;
    const WindowState state = GENERATE(WindowState::NORMAL, WindowState::MAXIMIZED);
    const Window window = must(create_window("wh-app-sdl-tests", WIDTH, HEIGHT, state, WindowMode::WINDOWED));
    int width = 0;
    int height = 0;
    REQUIRE(SDL_GetWindowSize(window.get(), &width, &height));
    CHECK(width == WIDTH);
    CHECK(height == HEIGHT);
    // A hidden window keeps the maximize for when it shows.
    const bool maximized = (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MAXIMIZED) != 0;
    CHECK(maximized == (state == WindowState::MAXIMIZED));
}

TEST_CASE("a window opens fullscreen or not, and goes into fullscreen and out of it", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    // Hidden, the window keeps each for when it shows.
    const WindowMode opened = GENERATE(WindowMode::WINDOWED, WindowMode::FULLSCREEN);
    const Window window = must(create_window("wh-app-sdl-tests", 320, 200, WindowState::NORMAL, opened));
    const auto fullscreen = [&window] { return (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN) != 0; };
    CHECK(fullscreen() == (opened == WindowMode::FULLSCREEN));

    must(set_window_mode(window, WindowMode::FULLSCREEN));
    CHECK(fullscreen());
    must(set_window_mode(window, WindowMode::WINDOWED));
    CHECK_FALSE(fullscreen());
}

// A hidden window keeps a minimize for when it shows too, so no test here sees
// one minimized.
TEST_CASE("a new window isn't minimized", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    CHECK_FALSE(is_minimized(window));
}

// A video driver without a desktop, as the tests' can be, can't minimize.
TEST_CASE("a window asked to minimize does, or says why it can't", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    const std::expected<void, std::string> minimized = minimize_window(window);
    CHECK((minimized.has_value() || !minimized.error().empty()));
}

TEST_CASE("a hidden window hasn't the keyboard", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    CHECK_FALSE(has_keyboard_focus(window));
}

// A window without the keyboard keeps the hold for when it has it.
TEST_CASE("a window holds the mouse, and lets it go", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    CHECK_FALSE(SDL_GetWindowRelativeMouseMode(window.get()));
    must(hold_mouse(window, true));
    CHECK(SDL_GetWindowRelativeMouseMode(window.get()));
    must(hold_mouse(window, false));
    CHECK_FALSE(SDL_GetWindowRelativeMouseMode(window.get()));
}

TEST_CASE("a window's screen shows a picture some times a second, or SDL doesn't know how many", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    if (const auto rate = refresh_rate(window)) {
        CHECK(*rate > 0.0F);
    }
}

TEST_CASE("a window has at least its size in pixels", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 320, 200, WindowState::NORMAL, WindowMode::WINDOWED));
    const PixelSize size = must(pixel_size(window));
    CHECK(size.width >= 320);
    CHECK(size.height >= 200);
}

TEST_CASE("text input starts and stops on a window, with its caret placed", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 320, 200, WindowState::NORMAL, WindowMode::WINDOWED));
    CHECK_FALSE(text_input_active(window.get()));

    must(start_text_input(window.get()));
    CHECK(text_input_active(window.get()));
    must(set_text_input_caret(window.get(), Caret{.x = 10.0F, .y = 20.0F, .height = 16.0F}));

    must(stop_text_input(window.get()));
    CHECK_FALSE(text_input_active(window.get()));
}

TEST_CASE("every cursor shape is made and set", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const CursorShape shape =
        GENERATE(CursorShape::ARROW, CursorShape::POINTER, CursorShape::TEXT, CursorShape::MOVE, CursorShape::RESIZE,
                 CursorShape::CROSS, CursorShape::UNAVAILABLE, CursorShape::WAIT);
    const Cursor cursor = must(create_cursor(shape));
    must(set_cursor(cursor));
}

TEST_CASE("an unknown video driver holds nothing", "[sdl]") {
    // Over a driver the environment names, which a hint of the usual priority
    // doesn't replace.
    REQUIRE(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "wh-no-such-driver", SDL_HINT_OVERRIDE));
    const bool held = Video().held();
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    CHECK_FALSE(held);
}

TEST_CASE("SDL names a device's GPU driver", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Video video;
    const GpuDevice device = must(create_gpu_device());
    CHECK_FALSE(gpu_driver(device).empty());
    // The one SDL picks is one of those it lists.
    CHECK(std::ranges::contains(gpu_drivers(), gpu_driver(device)));
}

TEST_CASE("a device is made on each GPU driver SDL lists, and on no driver it hasn't", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Video video;
    const std::vector<std::string> drivers = gpu_drivers();
    REQUIRE_FALSE(drivers.empty());
    for (const std::string& driver : drivers) {
        CAPTURE(driver);
        const GpuDevice device = must(create_gpu_device(driver));
        CHECK(gpu_driver(device) == driver);
    }

    CHECK_FALSE(create_gpu_device("wh-no-such-driver").has_value());
}

TEST_CASE("a second device can't make a window's swapchain", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const GpuDevice other = must(create_gpu_device());
    CHECK_FALSE(create_swapchain(other, screen.window).has_value());
}

TEST_CASE("dropping a repeated swapchain keeps the window's first", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    {
        const Swapchain again = must(create_swapchain(screen.device, screen.window));
    }

    draw_frame(screen);
}

TEST_CASE("a swapchain says the format of its textures", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    CHECK(swapchain_format(screen.swapchain) != SDL_GPU_TEXTUREFORMAT_INVALID);
}

TEST_CASE("a swapchain's window says its size in pixels", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const PixelSize size = must(pixel_size(screen.swapchain));
    const PixelSize window_size = must(pixel_size(screen.window));
    CHECK(size.width == window_size.width);
    CHECK(size.height == window_size.height);
}

TEST_CASE("a swapchain draws without vsync, where the GPU has a way, and with it again", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    if (const auto off = set_vsync(screen.swapchain, false); !off) {
        CHECK(off.error() == "the GPU shows a frame only on the screen's refresh");
    }

    draw_frame(screen);
    CHECK(set_vsync(screen.swapchain, true).has_value());
    draw_frame(screen);
}

TEST_CASE("an unknown GPU driver makes no device", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Video video;
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "wh-no-such-driver");
    const bool created = create_gpu_device().has_value();
    SDL_ResetHint(SDL_HINT_GPU_DRIVER);
    CHECK_FALSE(created);
}

TEST_CASE("a hidden window draws a frame", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    draw_frame(screen);
    draw_frame(screen);
}

TEST_CASE("a swapchain texture is the window's size in pixels", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    CommandBuffer buffer = must(CommandBuffer::acquire(screen.device));
    const SwapchainTexture texture = must(buffer.acquire_swapchain_texture(screen.swapchain));
    must(buffer.submit());
    if (texture.texture == nullptr) {
        SKIP("no swapchain texture for a hidden window");
    }

    const PixelSize size = must(pixel_size(screen.window));
    CHECK(texture.width == static_cast<std::uint32_t>(size.width));
    CHECK(texture.height == static_cast<std::uint32_t>(size.height));
}

TEST_CASE("a buffer dropped unsubmitted is cancelled or submitted", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    {
        const CommandBuffer cancelled = must(CommandBuffer::acquire(screen.device));
    }
    {
        CommandBuffer holding = must(CommandBuffer::acquire(screen.device));
        must(holding.acquire_swapchain_texture(screen.swapchain));
    }

    draw_frame(screen);
}

TEST_CASE("a buffer runs its submitted callbacks only when it is submitted", "[sdl]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    int cancelled = 0;
    {
        const CommandBuffer buffer = must(CommandBuffer::acquire(screen.device));
        buffer.after_submit([&cancelled] { ++cancelled; });
    }
    CHECK(cancelled == 0);

    int submitted = 0;
    CommandBuffer moved = must(CommandBuffer::acquire(screen.device));
    moved.after_submit([&submitted] { ++submitted; });
    CommandBuffer buffer(std::move(moved));
    CHECK(submitted == 0);
    must(buffer.submit());
    CHECK(submitted == 1);
}

TEST_CASE("events poll in order, skipping the ones not modelled", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    CHECK_FALSE(poll_event().has_value());

    push(SDL_EVENT_QUIT);
    push(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    push(UNKNOWN_APP_EVENT);
    push_resized(800, 600);
    push(SDL_EVENT_WINDOW_MAXIMIZED);
    push(SDL_EVENT_WINDOW_MOVED);
    push(SDL_EVENT_WINDOW_RESTORED);
    push(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    push(SDL_EVENT_WINDOW_LEAVE_FULLSCREEN);
    push(SDL_EVENT_WINDOW_FOCUS_LOST);
    push(SDL_EVENT_WINDOW_FOCUS_GAINED);
    push(SDL_EVENT_DISPLAY_ADDED);
    push(SDL_EVENT_DISPLAY_REMOVED);
    push(SDL_EVENT_WINDOW_DISPLAY_CHANGED);
    push(SDL_EVENT_DISPLAY_MOVED);
    push(SDL_EVENT_QUIT);
    CHECK(std::holds_alternative<Quit>(poll_event().value()));
    CHECK(std::holds_alternative<WindowCloseRequested>(poll_event().value()));
    const auto resized = std::get<WindowResized>(poll_event().value());
    CHECK(resized.width == 800);
    CHECK(resized.height == 600);
    CHECK(std::holds_alternative<WindowMaximized>(poll_event().value()));
    CHECK(std::holds_alternative<WindowRestored>(poll_event().value()));
    CHECK(std::holds_alternative<WindowEnteredFullscreen>(poll_event().value()));
    CHECK(std::holds_alternative<WindowLeftFullscreen>(poll_event().value()));
    CHECK(std::holds_alternative<WindowFocusLost>(poll_event().value()));
    CHECK(std::holds_alternative<WindowFocusGained>(poll_event().value()));
    for (int changed = 0; changed < 3; ++changed) {
        CHECK(std::holds_alternative<ScreensChanged>(poll_event().value()));
    }

    CHECK(std::holds_alternative<Quit>(poll_event().value()));
    CHECK_FALSE(poll_event().has_value());
}

TEST_CASE("screens have names of their own, a second of the same name numbered", "[sdl]") {
    const std::vector<std::string> names{"DELL U2720Q", "", "DELL U2720Q", "LG", "DELL U2720Q"};
    CHECK(distinct_screen_names(names) ==
          std::vector<std::string>{"DELL U2720Q", "Screen 2", "DELL U2720Q (2)", "LG", "DELL U2720Q (3)"});
    CHECK(distinct_screen_names({}).empty());
    // A made-up name or number that a screen has already is passed.
    const std::vector<std::string> clashing{"Screen 2", "", "LG", "LG (2)", "LG"};
    CHECK(distinct_screen_names(clashing) ==
          std::vector<std::string>{"Screen 2", "Screen 2 (2)", "LG", "LG (2)", "LG (3)"});
}

TEST_CASE("a saved screen is found by its monitor's id, and by its name where no monitor has the id", "[sdl]") {
    const std::vector<std::string> ids{R"(\\?\DISPLAY#GSM5B7F#1)", "", R"(\\?\DISPLAY#GSM5B7F#2)"};
    const std::vector<std::string> names{"LG", "Screen 2", "LG (2)"};
    // Two monitors of the same name swapped in the system's list: the id
    // finds the one saved, whatever its name is now.
    CHECK(saved_screen_place(ids, names, {.name = "LG", .id = ids[2]}) == 2);
    CHECK(saved_screen_place(ids, names, {.name = "LG (2)", .id = ids[0]}) == 0);
    // An id no monitor has now, as one plugged into another port, or none.
    CHECK(saved_screen_place(ids, names, {.name = "LG (2)", .id = "wh-no-such-monitor"}) == 2);
    CHECK(saved_screen_place(ids, names, {.name = "Screen 2"}) == 1);
    // Neither, and an empty name or id, which no screen is.
    CHECK_FALSE(saved_screen_place(ids, names, {.name = "DELL", .id = "wh-no-such-monitor"}).has_value());
    CHECK_FALSE(saved_screen_place(ids, names, {}).has_value());
    CHECK_FALSE(saved_screen_place({}, {}, {.name = "LG", .id = ids[0]}).has_value());
}

TEST_CASE("a window opens on the screen named, and moves to one by its name, as maximized and fullscreen as it was",
          "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const std::vector<std::string> names = screen_names();
    REQUIRE_FALSE(names.empty());
    // A hidden window's maximize and fullscreen wait for it to show, so how
    // it looks after a move is left to a check with a window that shows on a
    // computer with two screens.
    const auto state = GENERATE(WindowState::NORMAL, WindowState::MAXIMIZED);
    const auto mode = GENERATE(WindowMode::WINDOWED, WindowMode::FULLSCREEN);
    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, state, mode, {.name = names.back()}));
    CHECK(window_screen(window).name == names.back());
    // The offscreen driver can't maximize.
    const auto looks = [&window] {
        return SDL_GetWindowFlags(window.get()) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN);
    };
    const SDL_WindowFlags opened = looks();

    // A video driver without windows of its own, as the offscreen one,
    // can't move them.
    if (const auto moved = move_to_screen(window, names.front())) {
        CHECK(moved->name == names.front());
        CHECK(window_screen(window) == *moved);
    }

    CHECK(looks() == opened);

    const auto nowhere = move_to_screen(window, "wh-no-such-screen");
    REQUIRE_FALSE(nowhere.has_value());
    CHECK(nowhere.error() == "no screen is named wh-no-such-screen");
}

TEST_CASE("a window is made hidden, shows when told to, and hides again", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window =
        must(create_window("wh-app-sdl-tests", 64, 64, WindowState::MAXIMIZED, WindowMode::FULLSCREEN));
    CHECK((SDL_GetWindowFlags(window.get()) & SDL_WINDOW_HIDDEN) != 0);
    // Shown only where no one sees it.
    if (video_driver() == "offscreen") {
        REQUIRE(show_window(window).has_value());
        CHECK((SDL_GetWindowFlags(window.get()) & SDL_WINDOW_HIDDEN) == 0);
        REQUIRE(hide_window(window).has_value());
        CHECK((SDL_GetWindowFlags(window.get()) & SDL_WINDOW_HIDDEN) != 0);
    }
}

TEST_CASE("a window goes in the middle of a screen's room, wherever the screen is, made to fit there", "[sdl]") {
    // A second screen, 1920 by 1080 less a 40 pixel taskbar, right of a
    // 2560 wide first and 206 pixels lower; and one left of the first, and
    // above it.
    const SDL_Rect right_lower{.x = 2560, .y = 206, .w = 1920, .h = 1040};
    const SDL_Rect left_higher{.x = -1920, .y = -300, .w = 1920, .h = 1040};
    const wh::sdl::WindowBorders frame{.top = 31, .left = 8, .bottom = 8, .right = 8};
    using Place = wh::sdl::WindowPlace;
    CHECK(centred_place(right_lower, frame, 1280, 720) == Place{.x = 2880, .y = 377, .width = 1280, .height = 720});
    CHECK(centred_place(left_higher, frame, 1280, 720) == Place{.x = -1600, .y = -129, .width = 1280, .height = 720});
    // Kept from a bigger screen: as big as fits, its title bar at the top.
    CHECK(centred_place(right_lower, frame, 2400, 1300) == Place{.x = 2568, .y = 237, .width = 1904, .height = 1001});
    CHECK(centred_place(right_lower, {}, 2400, 600) == Place{.x = 2560, .y = 426, .width = 1920, .height = 600});
}

TEST_CASE("a window too big for its screen is made to fit as it opens there, and as it moves there", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const std::vector<std::string> names = screen_names();
    REQUIRE_FALSE(names.empty());
    constexpr int TOO_BIG = 20000;
    const Window window =
        must(create_window("wh-app-sdl-tests", TOO_BIG, TOO_BIG, WindowState::NORMAL, WindowMode::WINDOWED));
    // The offscreen driver fits it but can't move it.
    std::ignore = move_to_screen(window, names.front());
    int width = 0;
    int height = 0;
    REQUIRE(SDL_GetWindowSize(window.get(), &width, &height));
    CHECK(width < TOO_BIG);
    CHECK(height < TOO_BIG);

    const Window opened = must(create_window("wh-app-sdl-tests", TOO_BIG, TOO_BIG, WindowState::NORMAL,
                                             WindowMode::WINDOWED, {.name = names.front()}));
    REQUIRE(SDL_GetWindowSize(opened.get(), &width, &height));
    CHECK(width < TOO_BIG);
    CHECK(height < TOO_BIG);
}

TEST_CASE("a window for a screen no one has opens where the system puts it", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED,
                                             {.name = "wh-no-such-screen", .id = "wh-no-such-monitor"}));
    CHECK(std::ranges::contains(screen_names(), window_screen(window).name));
}

TEST_CASE("waiting returns the next event, past the ones not modelled", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    Gamepads gamepads;
    while (poll_event(gamepads).has_value()) {
    }

    // Queued before the wait, so the test never sleeps.
    push(UNKNOWN_APP_EVENT);
    push(SDL_EVENT_WINDOW_MOVED);
    push(SDL_EVENT_QUIT);
    CHECK(std::holds_alternative<Quit>(wait_event(gamepads).value()));
}

TEST_CASE("a wait with its time up returns no event", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    Gamepads gamepads;
    while (poll_event(gamepads).has_value()) {
    }

    // The time is up already, so the test never sleeps.
    CHECK_FALSE(wait_event(gamepads, ticks()).has_value());
    push(SDL_EVENT_QUIT);
    CHECK(std::holds_alternative<Quit>(wait_event(gamepads, ticks() + 1000).value()));
}

TEST_CASE("key and text events poll as ours, every key as SDL numbers it", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    CHECK_FALSE(poll_event().has_value());

    constexpr SDL_Keymod SHIFT_AND_CAPS = SDL_KMOD_LSHIFT | SDL_KMOD_CAPS;
    push_key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, SDLK_A, SHIFT_AND_CAPS, true);
    push_key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_SOFTLEFT, SDLK_SOFTLEFT, SDL_KMOD_NONE, false);
    push_key(SDL_EVENT_KEY_UP, SDL_SCANCODE_A, SDLK_A, SDL_KMOD_NONE, false);
    push_text(TYPED);

    const auto down = std::get<KeyChanged>(poll_event().value());
    CHECK(down.key == SDL_SCANCODE_A);
    CHECK(down.layout_key == SDLK_A);
    CHECK(down.down);
    CHECK(down.repeat);
    CHECK(down.modifiers == Modifiers{.shift = true, .caps_lock = true});

    const auto soft = std::get<KeyChanged>(poll_event().value());
    CHECK(soft.key == SDL_SCANCODE_SOFTLEFT);
    CHECK(soft.layout_key == SDLK_SOFTLEFT);

    const auto up = std::get<KeyChanged>(poll_event().value());
    CHECK(up.key == SDL_SCANCODE_A);
    CHECK_FALSE(up.down);
    CHECK_FALSE(up.repeat);
    CHECK(up.modifiers == Modifiers{});

    CHECK(std::get<TextTyped>(poll_event().value()).text == TYPED);
    CHECK_FALSE(poll_event().has_value());
}

TEST_CASE("a key polls where it is and what its layout names there", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    // QWERTZ's Z, where QWERTY has Y.
    push_key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_Y, SDLK_Z, SDL_KMOD_NONE, false);
    const auto changed = std::get<KeyChanged>(poll_event().value());
    CHECK(changed.key == SDL_SCANCODE_Y);
    CHECK(changed.layout_key == SDLK_Z);
}

TEST_CASE("UTF-8 text is its code points, a broken sequence U+FFFD", "[sdl]") {
    CHECK(code_points(TYPED) == U"z\u0142");
    CHECK(code_points("a\xC5") == U"a\uFFFD");
    CHECK(code_points(std::string_view("a\0b", 3)) == U"a");
    CHECK(code_points("").empty());
}

TEST_CASE("mouse events poll in pixels, with the modifiers held when polled", "[sdl]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const Window window = must(create_window("wh-app-sdl-tests", 64, 64, WindowState::NORMAL, WindowMode::WINDOWED));
    const SDL_WindowID id = SDL_GetWindowID(window.get());
    const float density = SDL_GetWindowPixelDensity(window.get());
    REQUIRE(density > 0.0F);
    while (poll_event().has_value()) {
    }

    constexpr SDL_WindowID NO_WINDOW = 0;
    constexpr Uint8 BUTTON_PAST_X2 = SDL_BUTTON_X2 + 1;
    push_button(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_X1, id, 10.0F, 20.0F);
    push_button(SDL_EVENT_MOUSE_BUTTON_UP, BUTTON_PAST_X2, id, 1.0F, 2.0F);
    push_motion(id, 3.0F, 4.0F, 0.5F, -1.5F);
    push_motion(NO_WINDOW, 3.0F, 4.0F, 0.5F, -1.5F);
    push_wheel(-2.5F, -2);
    push(SDL_EVENT_WINDOW_MOUSE_LEAVE);
    SDL_SetModState(SDL_KMOD_LCTRL);

    const auto pressed = std::get<MouseButtonChanged>(poll_event().value());
    CHECK(pressed.button == SDL_BUTTON_X1);
    CHECK(pressed.down);
    CHECK(pressed.x == 10.0F * density);
    CHECK(pressed.y == 20.0F * density);
    CHECK(pressed.modifiers == Modifiers{.ctrl = true});

    // A mouse's extra buttons poll too, by SDL's number.
    const auto extra = std::get<MouseButtonChanged>(poll_event().value());
    CHECK(extra.button == BUTTON_PAST_X2);
    CHECK_FALSE(extra.down);

    const auto moved = std::get<MouseMoved>(poll_event().value());
    CHECK(moved.x == 3.0F * density);
    CHECK(moved.y == 4.0F * density);
    CHECK(moved.dx == 0.5F);
    CHECK(moved.dy == -1.5F);

    // A window SDL doesn't know leaves the position as it came.
    const auto unscaled = std::get<MouseMoved>(poll_event().value());
    CHECK(unscaled.x == 3.0F);
    CHECK(unscaled.y == 4.0F);

    const auto turned = std::get<MouseWheel>(poll_event().value());
    CHECK(turned.y == -2.5F);
    CHECK(turned.notches_x == 0);
    CHECK(turned.notches_y == -2);
    CHECK(turned.modifiers == Modifiers{.ctrl = true});

    CHECK(std::holds_alternative<MouseLeft>(poll_event().value()));
    CHECK_FALSE(poll_event().has_value());
    SDL_SetModState(SDL_KMOD_NONE);
}

TEST_CASE("preferred_country returns empty or two ASCII letters", "[app]") {
    const std::string country = wh::sdl::preferred_country();
    if (!country.empty()) {
        REQUIRE(country.size() == 2);
        const auto is_letter = [](char letter) {
            return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
        };
        CHECK(is_letter(country[0]));
        CHECK(is_letter(country[1]));
    }

    CHECK(wh::sdl::preferred_country() == country);
}

TEST_CASE("country_from_locales picks the first valid two-letter ASCII country", "[app]") {
    CHECK(wh::sdl::country_from_locales(nullptr, 1).empty());

    SDL_Locale empty_country{.language = "en", .country = nullptr};
    SDL_Locale non_letter{.language = "en", .country = "00"};
    SDL_Locale second_non_letter{.language = "en", .country = "A0"};
    SDL_Locale wrong_length{.language = "en", .country = "USA"};
    SDL_Locale valid{.language = "pl", .country = "pl"};
    SDL_Locale later{.language = "en", .country = "GB"};

    const std::array<const SDL_Locale*, 6> mixed{&empty_country, &non_letter, &second_non_letter,
                                                 &wrong_length,  &valid,      &later};
    CHECK(wh::sdl::country_from_locales(mixed.data(), 0).empty());
    CHECK(wh::sdl::country_from_locales(mixed.data(), -1).empty());
    CHECK(wh::sdl::country_from_locales(mixed.data(), static_cast<int>(mixed.size())) == "pl");

    // Exhausted non-null-terminated list with no valid entry returns empty.
    const std::array<const SDL_Locale*, 3> none_valid{&empty_country, &non_letter, &second_non_letter};
    CHECK(wh::sdl::country_from_locales(none_valid.data(), static_cast<int>(none_valid.size())).empty());

    // Stops at a null entry before `count`.
    const std::array<const SDL_Locale*, 3> terminated{&empty_country, nullptr, &valid};
    CHECK(wh::sdl::country_from_locales(terminated.data(), static_cast<int>(terminated.size())).empty());
}
