// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/rmlui/hint_glyph.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/shown_text.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/input/text_input.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>

#include <support/captured_logs.hh>
#include <support/offscreen.hh>
#include <support/shown_words.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <RmlUi/Core/Log.h>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <spdlog/common.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using wh::rmlui::PageFields;
using wh::rmlui::PageLayer;
using wh::rmlui::PageRows;
using wh::rmlui::PageValues;
using wh::rmlui::ShownText;
using wh::rmlui::UI;
using wh::rmlui::test::shown_cursor;
using wh::rmlui::test::shown_words;
using wh::sdl::base_folder;
using wh::sdl::CommandBuffer;
using wh::sdl::create_gpu_device;
using wh::sdl::create_swapchain;
using wh::sdl::create_window;
using wh::sdl::gpu_available;
using wh::sdl::GpuDevice;
using wh::sdl::PixelSize;
using wh::sdl::Swapchain;
using wh::sdl::SwapchainTexture;
using wh::sdl::text_input_active;
using wh::sdl::Video;
using wh::sdl::Window;
using wh::sdl::WindowMode;
using wh::sdl::WindowState;
using wh::testing::CapturedLogs;
using wh::testing::Colour;
using wh::testing::draw_offscreen;
using wh::testing::Logged;
using wh::testing::Picture;
using wh::testing::TempFolder;
using wh::ui::ActionChanged;
using wh::ui::Key;
using wh::ui::KeyChanged;
using wh::ui::PointerButton;
using wh::ui::PointerButtonChanged;
using wh::ui::PointerLeft;
using wh::ui::PointerMoved;
using wh::ui::PointerWheel;
using wh::ui::Sound;
using wh::ui::TextTyped;
using wh::ui::UIAction;

namespace {

// Where controls.rml puts its box, its list and its field, and where it
// leaves the page empty.
constexpr float ON_BOX_X = 50.0F;
constexpr float ON_BOX_Y = 20.0F;
constexpr float ON_LIST_X = 250.0F;
constexpr float ON_FIELD_Y = 115.0F;
// Just inside #named, left of its text.
constexpr float ON_NAMED_START_X = 2.0F;
constexpr float ON_NAMED_Y = 165.0F;
constexpr float EMPTY_X = 300.0F;
constexpr float EMPTY_Y = 180.0F;

// Where actions.rml puts its buttons and the mark inside the first.
constexpr float ON_FIRST_X = 50.0F;
constexpr float ON_SECOND_X = 170.0F;
constexpr float ON_BUTTON_Y = 30.0F;
constexpr float ON_MARK_X = 10.0F;
constexpr float ON_MARK_Y = 10.0F;
constexpr float ON_PLAIN_Y = 120.0F;
// On focus_shows.rml: the box that asks for `about`, under the first button,
// and the buttons that name a missing value and none, on the right; on
// blur_shows.rml, the button that sets nothing is where the missing one is,
// and on focus_shows_bound.rml the third.
constexpr float ON_ABOUT_Y = 120.0F;
constexpr float ON_MISSING_X = 265.0F;
constexpr float ON_UNNAMED_Y = 120.0F;

// Where values.rml puts its buttons.
constexpr float ON_SHOWN_X = 45.0F;
constexpr float ON_NAMED_X = 155.0F;
constexpr float ON_CLASSED_X = 265.0F;
constexpr float ON_VALUES_Y = 20.0F;
constexpr float ON_LABEL_X = 5.0F;
constexpr float ON_LABEL_Y = 120.0F;

// rows.rml's rows, 30 pixels each from the top.
constexpr float ON_ROW_X = 160.0F;
constexpr float ON_FIRST_ROW_Y = 15.0F;
constexpr float ROW_HEIGHT = 30.0F;

// Past scaled.rml's box at 1x, and inside it at 2x.
constexpr float PAST_SMALL_BOX = 150.0F;

// focus_scroll.rml's last row, once the list has scrolled to its end.
constexpr float ON_LAST_SCROLLED_ROW_Y = 185.0F;

// Where focus_lights.rml puts the part inside the button in its row.
constexpr float ON_INSIDE_PART_X = 130.0F;
constexpr float ON_INSIDE_PART_Y = 10.0F;

// stepper.rml's arrows, at the two ends of its stepper.
constexpr float ON_LESS_ARROW_X = 10.0F;
constexpr float ON_MORE_ARROW_X = 80.0F;
constexpr float ON_STEPPER_Y = 20.0F;

constexpr KeyChanged ENTER_DOWN{.key = Key::RETURN, .down = true};
constexpr KeyChanged ENTER_UP{.key = Key::RETURN, .down = false};
constexpr KeyChanged DOWN_DOWN{.key = Key::DOWN, .down = true};
constexpr KeyChanged SHIFT_TAB_DOWN{.key = Key::TAB, .down = true, .modifiers = {.shift = true}};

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
    Window window = must(create_window("wh-app-rmlui-tests", 320, 200, WindowState::NORMAL, WindowMode::WINDOWED));
    GpuDevice device = must(create_gpu_device());
    Swapchain swapchain = must(create_swapchain(device, window));
    return {.video = std::move(video),
            .window = std::move(window),
            .device = std::move(device),
            .swapchain = std::move(swapchain)};
}

PointerButtonChanged left_button(bool down, float x, float y) {
    return {.button = PointerButton::LEFT, .down = down, .x = x, .y = y};
}

// The pages laid out, as at the start of a frame.
void lay_out(UI& ui) { ui.update({.width = 320, .height = 200}); }

std::filesystem::path page_file(std::string_view name) { return must(base_folder()) / "pages" / name; }

// Everything a page could take, at a place controls.rml leaves empty.
struct EmptyPlace {
    bool moved = false;
    bool pressed = false;
    bool released = false;
    bool turned = false;
    bool key = false;
    bool typed = false;
};

EmptyPlace at_empty_place(UI& ui) {
    return {.moved = ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}),
            .pressed = ui.apply(left_button(true, EMPTY_X, EMPTY_Y)),
            .released = ui.apply(left_button(false, EMPTY_X, EMPTY_Y)),
            .turned = ui.apply(PointerWheel{.y = -1.0F}),
            .key = ui.apply(KeyChanged{.key = Key::A, .down = true}),
            .typed = ui.apply(TextTyped{.text = "a"})};
}

void check_all_taken(const EmptyPlace& place) {
    CHECK(place.moved);
    CHECK(place.pressed);
    CHECK(place.released);
    CHECK(place.turned);
    CHECK(place.key);
    CHECK(place.typed);
}

void check_none_taken(const EmptyPlace& place) {
    CHECK_FALSE(place.moved);
    CHECK_FALSE(place.pressed);
    CHECK_FALSE(place.released);
    CHECK_FALSE(place.turned);
    CHECK_FALSE(place.key);
    CHECK_FALSE(place.typed);
}

// A press and a release of the left button at one place.
void click(UI& ui, float x, float y) {
    CHECK(ui.apply(left_button(true, x, y)));
    CHECK(ui.apply(left_button(false, x, y)));
}

void press_enter(UI& ui) {
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.apply(ENTER_UP));
}

// A press and a release of an action, both taken.
void press_action(UI& ui, UIAction action) {
    CHECK(ui.apply(ActionChanged{.action = action, .down = true}));
    CHECK(ui.apply(ActionChanged{.action = action, .down = false}));
}

// values.rml's values, each showing its button.
PageValues shown_values() {
    return {{"shown", true}, {"named", std::string("first")}, {"gone", false}, {"label", std::string("WWW")}};
}

// The actions of a click on each of values.rml's buttons.
std::vector<std::string> click_values(UI& ui) {
    lay_out(ui);
    click(ui, ON_SHOWN_X, ON_VALUES_Y);
    click(ui, ON_NAMED_X, ON_VALUES_Y);
    click(ui, ON_CLASSED_X, ON_VALUES_Y);
    click(ui, ON_LABEL_X, ON_LABEL_Y);
    return ui.take_actions();
}

// A row of rows.rml: a button with `action` and `title`, there while `shown`.
PageFields row(std::string_view action, bool shown = true) {
    return {{"action", std::string(action)}, {"title", std::string(action)}, {"shown", shown}};
}

// The actions of a click on each of the first `places` of rows.rml's rows,
// from the top.
std::vector<std::string> click_rows(UI& ui, int places) {
    lay_out(ui);
    for (int place = 0; place < places; ++place) {
        // A place without a row takes the click, as a menu takes every
        // event, and asks nothing.
        click(ui, ON_ROW_X, ON_FIRST_ROW_Y + (ROW_HEIGHT * static_cast<float>(place)));
    }

    return ui.take_actions();
}

std::filesystem::path font_file() { return must(base_folder()) / "fonts" / "LatoLatin-Regular.ttf"; }

// Whether a click `pixels` right and down of scaled.rml's top left corner is
// on its box, on a frame of `size` pixels.
bool on_scaled_box(UI& ui, const PixelSize& size, float pixels) {
    ui.update(size);
    click(ui, pixels, pixels);
    return ui.take_actions() == std::vector<std::string>{"box"};
}

}  // namespace

TEST_CASE("a page shows and draws over the frames", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("title", page_file("title.rml"), PageLayer::MENU));
    // The page lays itself out again at the new scale.
    ui.set_scale(2.0F);
    for (int frame = 0; frame < 3; ++frame) {
        CommandBuffer buffer = must(CommandBuffer::acquire(screen.device));
        const SwapchainTexture texture = must(buffer.acquire_swapchain_texture(screen.swapchain));
        if (texture.texture != nullptr) {
            ui.update({.width = static_cast<int>(texture.width), .height = static_cast<int>(texture.height)});
            ui.draw(buffer, texture);
        }

        must(buffer.submit());
    }
}

TEST_CASE("a page grows with the frame, and lays itself out again as it's resized", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("scaled", page_file("scaled.rml"), PageLayer::MENU));
    // The box is 100 dp: 100 pixels at 1280 by 720, 200 at 2560 by 1440.
    CHECK_FALSE(on_scaled_box(ui, {.width = 1280, .height = 720}, PAST_SMALL_BOX));
    CHECK(on_scaled_box(ui, {.width = 2560, .height = 1440}, PAST_SMALL_BOX));
    CHECK_FALSE(on_scaled_box(ui, {.width = 2560, .height = 720}, PAST_SMALL_BOX));
}

TEST_CASE("on a frame smaller than 1280 by 720 a page shows at 1x", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("scaled", page_file("scaled.rml"), PageLayer::MENU));
    CHECK_FALSE(on_scaled_box(ui, {.width = 640, .height = 480}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 1.0F);
}

TEST_CASE("a scale set holds whatever the frame's size, until it's taken off", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("scaled", page_file("scaled.rml"), PageLayer::MENU));
    ui.set_scale(2.0F);
    CHECK(on_scaled_box(ui, {.width = 1280, .height = 960}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 2.0F);
    ui.set_scale(1.0F);
    CHECK_FALSE(on_scaled_box(ui, {.width = 2560, .height = 1440}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 1.0F);
    ui.set_scale(std::nullopt);
    CHECK(on_scaled_box(ui, {.width = 2560, .height = 1440}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 2.0F);
}

TEST_CASE("a scale set too big for the frame is held so the frame holds 640 by 480 dp", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("scaled", page_file("scaled.rml"), PageLayer::MENU));
    ui.set_scale(3.0F);
    // 640 by 480 holds 640 by 480 dp at 1x, so the box stays 100 pixels.
    CHECK_FALSE(on_scaled_box(ui, {.width = 640, .height = 480}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 1.0F);
    // And as the window grows the scale set comes back.
    CHECK(on_scaled_box(ui, {.width = 1920, .height = 1440}, PAST_SMALL_BOX));
    CHECK(ui.scale() == 3.0F);
}

TEST_CASE("a page's round corners are drawn soft, over what the frame had", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The UI takes 2x when the GPU has no 4x; with neither it draws at 1x.
    const Screen screen = hidden_screen();
    const SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(screen.device.get(), screen.window.get());
    if (!SDL_GPUTextureSupportsSampleCount(screen.device.get(), format, SDL_GPU_SAMPLECOUNT_2)) {
        SKIP("the GPU has no multisampling for the window's format");
    }

    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("round", page_file("round.rml"), PageLayer::MENU));

    constexpr SDL_FColor GREEN{.r = 0.0F, .g = 1.0F, .b = 0.0F, .a = 1.0F};
    constexpr Colour GREEN_PIXEL{0, 255, 0, 255};
    constexpr Colour WHITE_PIXEL{255, 255, 255, 255};
    const Picture picture = draw_offscreen(screen.device, screen.window, 320, 200, GREEN,
                                           [&](const CommandBuffer& buffer, const SwapchainTexture& frame) {
                                               lay_out(ui);
                                               ui.draw(buffer, frame);
                                           });
    // round.rml's box, and the frame showing through the empty page.
    CHECK(picture.at(80, 60) == WHITE_PIXEL);
    CHECK(picture.at(300, 180) == GREEN_PIXEL);

    // The box's top left corner, rounded by 40 px.
    bool soft = false;
    for (std::uint32_t y = 20; y < 60; ++y) {
        for (std::uint32_t x = 20; x < 60; ++x) {
            const Colour pixel = picture.at(x, y);
            soft = soft || (pixel != WHITE_PIXEL && pixel != GREEN_PIXEL);
        }
    }

    CHECK(soft);
}

TEST_CASE("an image shows the picture the app set by its name, from the next draw", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("picture", page_file("picture.rml"), PageLayer::MENU));

    constexpr SDL_FColor GREEN{.r = 0.0F, .g = 1.0F, .b = 0.0F, .a = 1.0F};
    constexpr Colour GREEN_PIXEL{0, 255, 0, 255};
    const auto drawn = [&] {
        return draw_offscreen(screen.device, screen.window, 320, 200, GREEN,
                              [&](const CommandBuffer& buffer, const SwapchainTexture& frame) {
                                  lay_out(ui);
                                  ui.draw(buffer, frame);
                              });
    };

    // None set yet: the image is clear.
    CHECK(drawn().at(50, 50) == GREEN_PIXEL);

    // Red on the left, blue on the right, sampled where the texels each side
    // are the same.
    must(ui.set_picture(
        "map", wh::rmlui::Picture{
                   .width = 4, .height = 1, .rgba = {255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255}}));
    const Picture first = drawn();
    CHECK(first.at(50, 50) == Colour{255, 0, 0, 255});
    CHECK(first.at(150, 50) == Colour{0, 0, 255, 255});
    CHECK(first.at(300, 50) == GREEN_PIXEL);

    // A picture set again takes the place of the one before, its alpha over
    // what is under it.
    must(ui.set_picture("map", wh::rmlui::Picture{.width = 2, .height = 1, .rgba = {0, 0, 255, 0, 0, 0, 255, 0}}));
    CHECK(drawn().at(50, 50) == GREEN_PIXEL);
    must(ui.set_picture("map",
                        wh::rmlui::Picture{.width = 2, .height = 1, .rgba = {255, 255, 255, 128, 255, 255, 255, 128}}));
    const Colour half = drawn().at(50, 50);
    CHECK(half[0] >= 126);
    CHECK(half[0] <= 130);
    CHECK(half[1] == 255);
}

TEST_CASE("an element's box is where it lies inside its padding, as the last update laid it out", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("box", page_file("box.rml"), PageLayer::MENU));

    // 10 and 30 pixels from the sides and 20 and 40 from the top and the
    // bottom, and 5 of padding inside that.
    ui.update({.width = 320, .height = 200});
    CHECK(ui.box("box", "room") == wh::rmlui::PageBox{.left = 15, .top = 25, .width = 270, .height = 130});
    ui.update({.width = 640, .height = 480});
    CHECK(ui.box("box", "room") == wh::rmlui::PageBox{.left = 15, .top = 25, .width = 590, .height = 410});

    // Edges between pixels go to the nearest: 10.6 to 31.2 across, and 20.4
    // to 29.9 down.
    CHECK(ui.box("box", "between") == wh::rmlui::PageBox{.left = 11, .top = 20, .width = 20, .height = 10});

    // The style takes one out, and the other with the element around it.
    CHECK_FALSE(ui.box("box", "gone"));
    CHECK_FALSE(ui.box("box", "inside-gone"));
    CHECK_FALSE(ui.box("box", "no-such-element"));
    CHECK_FALSE(ui.box("no-such-page", "room"));
}

TEST_CASE("the words an element shows are the text of each element in it the style doesn't take out", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("words", {{"count", std::string("3")}}));
    must(ui.show("words", page_file("words.rml"), PageLayer::MENU));
    lay_out(ui);
    // Trimmed, a space between two, and the model's value as bound.
    CHECK(shown_words(ui, "words", "card") == "Worms 3 left");
    must(ui.set_value("words", "count", std::string("12")));
    lay_out(ui);
    CHECK(shown_words(ui, "words", "card") == "Worms 12 left");
    CHECK(shown_words(ui, "words", "empty") == "");

    // The style takes one out with the element around it.
    CHECK_FALSE(shown_words(ui, "words", "inside-out"));
    CHECK_FALSE(shown_words(ui, "words", "no-such-element"));
    CHECK_FALSE(shown_words(ui, "no-such-page", "card"));
}

TEST_CASE("the cursor over an element is its style's, or the one of the element around it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("words", {{"count", std::string("3")}}));
    must(ui.show("words", page_file("words.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(shown_cursor(ui, "words", "card") == "wait");
    CHECK(shown_cursor(ui, "words", "empty") == "wait");
    CHECK_FALSE(shown_cursor(ui, "words", "inside-out"));
    CHECK_FALSE(shown_cursor(ui, "no-such-page", "card"));
}

TEST_CASE("a picture whose bytes aren't its size is an error", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.set_picture("map", wh::rmlui::Picture{.width = 2, .height = 1, .rgba = {1, 2, 3, 4}}));
    CHECK_FALSE(ui.set_picture("map", wh::rmlui::Picture{.width = 0, .height = 1, .rgba = {}}));
    CHECK_FALSE(ui.set_picture("map", wh::rmlui::Picture{.width = -1, .height = -4, .rgba = {1, 2, 3, 4}}));
    CHECK(ui.set_picture("map", wh::rmlui::Picture{.width = 1, .height = 1, .rgba = {1, 2, 3, 4}}));
}

TEST_CASE("an image shows a picture whose name looks like a folder's", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("picture", page_file("picture.rml"), PageLayer::MENU));
    must(ui.set_picture("maps/a\\b", wh::rmlui::Picture{.width = 1, .height = 1, .rgba = {255, 0, 0, 255}}));
    const Picture drawn =
        draw_offscreen(screen.device, screen.window, 320, 200, SDL_FColor{.r = 0.0F, .g = 1.0F, .b = 0.0F, .a = 1.0F},
                       [&](const CommandBuffer& buffer, const SwapchainTexture& frame) {
                           lay_out(ui);
                           ui.draw(buffer, frame);
                       });
    CHECK(drawn.at(50, 150) == Colour{255, 0, 0, 255});
}

TEST_CASE("a page file that isn't there is an error", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.show("missing", page_file("no-such-page.rml"), PageLayer::MENU).has_value());
    // No page was shown, so the game still hears everything.
    lay_out(ui);
    check_none_taken(at_empty_place(ui));
}

TEST_CASE("a page on MENU or DIALOG takes all input, one on HUD or OVERLAY only what it uses", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    const auto [layer, holds] = GENERATE(std::pair(PageLayer::HUD, false), std::pair(PageLayer::MENU, true),
                                         std::pair(PageLayer::DIALOG, true), std::pair(PageLayer::OVERLAY, false));
    CAPTURE(std::to_underlying(layer));
    must(ui.show("controls", page_file("controls.rml"), layer));
    lay_out(ui);
    CHECK(ui.holds_input() == holds);
    if (holds) {
        check_all_taken(at_empty_place(ui));
    } else {
        check_none_taken(at_empty_place(ui));
    }
}

TEST_CASE("a page shown by a name already shown takes the place of the one before", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("controls", page_file("controls.rml"), PageLayer::MENU));
    must(ui.show("controls", page_file("controls.rml"), PageLayer::HUD));
    lay_out(ui);
    check_none_taken(at_empty_place(ui));
    // Only one page is left to take what's on its box.
    CHECK(ui.apply(PointerMoved{.x = ON_BOX_X, .y = ON_BOX_Y}));
}

TEST_CASE("the UI says on which layers a page is shown", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.shows(PageLayer::DIALOG));
    must(ui.show("menu", page_file("title.rml"), PageLayer::MENU));
    must(ui.show("question", page_file("actions.rml"), PageLayer::DIALOG));
    CHECK(ui.shows(PageLayer::MENU));
    CHECK(ui.shows(PageLayer::DIALOG));
    CHECK_FALSE(ui.shows(PageLayer::HUD));
    CHECK_FALSE(ui.shows(PageLayer::OVERLAY));

    ui.hide("question");
    CHECK_FALSE(ui.shows(PageLayer::DIALOG));
    CHECK(ui.shows(PageLayer::MENU));
}

TEST_CASE("hiding the last menu gives the game its input back", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("hud", page_file("controls.rml"), PageLayer::HUD));
    must(ui.show("menu", page_file("title.rml"), PageLayer::MENU));
    must(ui.show("dialog", page_file("title.rml"), PageLayer::DIALOG));
    lay_out(ui);
    check_all_taken(at_empty_place(ui));

    ui.hide("dialog");
    check_all_taken(at_empty_place(ui));
    // A name not shown changes nothing.
    ui.hide("dialog");
    ui.hide("no-such-page");
    check_all_taken(at_empty_place(ui));

    ui.hide("menu");
    lay_out(ui);
    CHECK_FALSE(ui.holds_input());
    check_none_taken(at_empty_place(ui));
    // The HUD under them still takes what's on its box.
    CHECK(ui.apply(PointerMoved{.x = ON_BOX_X, .y = ON_BOX_Y}));
}

TEST_CASE("a click asks for the action of the element under it, or of the nearest one around it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(ui.take_actions().empty());

    click(ui, ON_FIRST_X, ON_BUTTON_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    // Each action is taken once.
    CHECK(ui.take_actions().empty());

    click(ui, ON_MARK_X, ON_MARK_Y);
    click(ui, ON_SECOND_X, ON_BUTTON_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"first", "second"});

    // A button with no action, and the page around the buttons, ask for
    // nothing.
    click(ui, ON_FIRST_X, ON_PLAIN_Y);
    click(ui, EMPTY_X, EMPTY_Y);
    CHECK(ui.take_actions().empty());
}

TEST_CASE("a dialog closing gives the focus back to the element of the page under it that had it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("named", page_file("named_focus.rml"), PageLayer::MENU));
    lay_out(ui);
    REQUIRE(ui.focused("named") == "second");

    // A dialog with nothing to focus takes the focus all the same, and gives
    // it back to the button that had it as it closes.
    must(ui.show("question", page_file("title.rml"), PageLayer::DIALOG));
    lay_out(ui);
    ui.hide("question");
    lay_out(ui);
    CHECK(ui.focused("named") == "second");
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"second"});
}

TEST_CASE("Enter asks for the action of the element with the focus", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    // A menu's page opens with the focus where it says.
    must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
    lay_out(ui);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
}

TEST_CASE("a menu's page opens with the focus on the element its body names", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    // The name wins over `autofocus` on the first button.
    must(ui.show("named", page_file("named_focus.rml"), PageLayer::MENU));
    lay_out(ui);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"second"});

    // On the HUD the page leaves the focus where it was, so Enter presses
    // nothing there.
    must(ui.show("named", page_file("named_focus.rml"), PageLayer::HUD));
    lay_out(ui);
    CHECK_FALSE(ui.apply(ENTER_DOWN));
    CHECK_FALSE(ui.apply(ENTER_UP));
    CHECK(ui.take_actions().empty());
}

TEST_CASE("a name in open-focus that can't take the focus is a warning", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const auto [file, name] =
        GENERATE(std::pair("wrong_focus.rml", "nowhere"), std::pair("unfocusable_focus.rml", "second"));
    CAPTURE(file);
    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("named", page_file(file), PageLayer::MENU));
    const auto warned = [&name](const Logged& entry) {
        return entry.level == spdlog::level::warn && entry.text.find(name) != std::string::npos;
    };
    CHECK(std::ranges::any_of(logs.logged(), warned));

    // The focus stays on the element marked `autofocus`.
    lay_out(ui);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
}

TEST_CASE("the first of the names in open-focus that takes the focus gets it, with no warning", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("named", page_file("fallback_focus.rml"), PageLayer::MENU));
    CHECK(logs.warnings().empty());

    lay_out(ui);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
}

TEST_CASE("a missing name in open-focus is skipped for the next that takes the focus", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("named", page_file("fallback_focus_missing.rml"), PageLayer::MENU));
    const auto warned = std::ranges::any_of(logs.logged(), [](const Logged& entry) {
        return entry.level == spdlog::level::warn && entry.text.find("missing") != std::string::npos;
    });
    CHECK(warned);

    lay_out(ui);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
}

TEST_CASE("an element that takes the focus sets the text its focus-shows names", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("card", PageValues{{"about", std::string()}}));
    // The box under the first button asks for the text as its action.
    const auto about = [&ui] {
        click(ui, ON_FIRST_X, ON_ABOUT_Y);
        return ui.take_actions();
    };

    // The app hears each text set too, in order.
    const auto shown = [](std::string_view text) {
        return ShownText{.model = "card", .name = "about", .text = std::string(text)};
    };
    using Shown = std::vector<ShownText>;

    // As the page opens, its first button takes the focus.
    must(ui.show("card", page_file("focus_shows.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(about() == std::vector<std::string>{"first"});
    CHECK(ui.take_shown() == Shown{shown("first")});

    // The mouse takes it to the second and back to the first. The text
    // stays as the focus leaves for the box.
    CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(about() == std::vector<std::string>{"second"});
    CHECK(about() == std::vector<std::string>{"second"});
    CHECK(ui.apply(PointerMoved{.x = ON_FIRST_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(about() == std::vector<std::string>{"first"});
    CHECK(ui.take_shown() == Shown{shown("second"), shown("first")});
    CHECK(ui.take_shown().empty());

    // A value the model hasn't, and no value at all, set nothing and warn.
    const CapturedLogs logs;
    const auto warned = [&logs](std::string_view shows) {
        return std::ranges::count_if(logs.logged(), [shows](const Logged& entry) {
            return entry.level == spdlog::level::warn && entry.text.find(shows) != std::string::npos;
        });
    };
    CHECK(ui.apply(PointerMoved{.x = ON_MISSING_X, .y = ON_BUTTON_Y}));
    CHECK(ui.apply(PointerMoved{.x = ON_MISSING_X, .y = ON_UNNAMED_Y}));
    lay_out(ui);
    CHECK(warned("card.gone=missing") == 1);
    CHECK(warned("focus-shows about") == 1);
    CHECK(about() == std::vector<std::string>{"first"});
    CHECK(ui.take_shown().empty());
}

TEST_CASE("an element whose focus-shows its page's values change as it keeps the focus sets the new text", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("card",
                      PageValues{{"about", std::string()}, {"kind", std::string("team")}, {"third", std::string()}}));
    const auto about = [&ui] {
        click(ui, ON_FIRST_X, ON_ABOUT_Y);
        return ui.take_actions();
    };
    const auto shown = [](std::string_view text) {
        return ShownText{.model = "card", .name = "about", .text = std::string(text)};
    };
    using Shown = std::vector<ShownText>;

    must(ui.show("card", page_file("focus_shows_bound.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("team")});

    // The first keeps the focus as its text changes: the text shows at once,
    // and an update that changes nothing sets nothing.
    must(ui.set_value("card", "kind", std::string("round-team")));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("round-team")});
    lay_out(ui);
    CHECK(ui.take_shown().empty());

    // A refresh, which lays nothing out, sets it as an update does. A click
    // on the box, which takes the focus, finds the text the page holds.
    must(ui.set_value("card", "kind", std::string("team")));
    ui.refresh();
    CHECK(ui.take_shown() == Shown{shown("team")});
    ui.refresh();
    CHECK(ui.take_shown().empty());
    CHECK(about() == std::vector<std::string>{"team"});

    // A change of an element without the focus sets nothing.
    CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("second")});
    must(ui.set_value("card", "kind", std::string("round-team")));
    lay_out(ui);
    CHECK(ui.take_shown().empty());
    CHECK(about() == std::vector<std::string>{"second"});

    // Back on the first, it sets the text it has now.
    CHECK(ui.apply(PointerMoved{.x = ON_FIRST_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("round-team")});

    // The third names none as it takes the focus from the second, and sets
    // nothing, with no warning. The one it gains as it keeps the focus it
    // sets, even the text the second set, and so does its next.
    const CapturedLogs logs;
    CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("second")});
    CHECK(ui.apply(PointerMoved{.x = ON_MISSING_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown().empty());
    must(ui.set_value("card", "third", std::string("second")));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("second")});
    must(ui.set_value("card", "third", std::string("third")));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("third")});
    CHECK(about() == std::vector<std::string>{"third"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("an element that loses the focus sets the text its blur-shows names, before the next sets its own", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("card", PageValues{{"about", std::string()}}));
    const auto about = [&ui] {
        click(ui, ON_FIRST_X, ON_ABOUT_Y);
        return ui.take_actions();
    };
    const auto shown = [](std::string_view text) {
        return ShownText{.model = "card", .name = "about", .text = std::string(text)};
    };
    using Shown = std::vector<ShownText>;

    must(ui.show("card", page_file("blur_shows.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("first")});

    // From the first to the second, the text is emptied and then set again.
    CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown(""), shown("second")});

    // To a button that names no text, it stays empty.
    CHECK(ui.apply(PointerMoved{.x = ON_MISSING_X, .y = ON_BUTTON_Y}));
    lay_out(ui);
    CHECK(ui.take_shown() == Shown{shown("")});
    CHECK(about().empty());
}

TEST_CASE("the app gives the focus to an element by its id, which sets its text", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("card", PageValues{{"about", std::string()}}));
    must(ui.show("card", page_file("focus_shows.rml"), PageLayer::MENU));
    lay_out(ui);
    std::ignore = ui.take_shown();
    std::ignore = ui.take_sounds();

    CHECK(ui.focused("card") == "first");
    CHECK(ui.focus("card", "second"));
    CHECK(ui.focused("card") == "second");
    CHECK(ui.focused("no-such-page").empty());
    CHECK(ui.take_shown() == std::vector<ShownText>{{.model = "card", .name = "about", .text = "second"}});
    // Quietly, as no key or mouse moved it.
    CHECK(ui.take_sounds().empty());
    // The box under the first button asks for the text as its action.
    lay_out(ui);
    click(ui, ON_FIRST_X, ON_ABOUT_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"second"});

    // No such element, and no such page, take nothing.
    CHECK_FALSE(ui.focus("card", "no-such-element"));
    CHECK_FALSE(ui.focus("no-such-page", "first"));
    CHECK(ui.take_shown().empty());
}

TEST_CASE("an element given the focus by the app scrolls into view", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("list", page_file("focus_scroll.rml"), PageLayer::MENU));
    lay_out(ui);

    // The list shows its first row at its top until the last row has the
    // focus; then the last row is there.
    click(ui, ON_ROW_X, ON_FIRST_ROW_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"row-0"});
    CHECK(ui.focus("list", "row-19"));
    lay_out(ui);
    click(ui, ON_ROW_X, ON_LAST_SCROLLED_ROW_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"row-19"});
}

TEST_CASE("a middle click or a held middle button starts no scroll of the list around it, on a control or not",
          "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));

    // focus_scroll.rml's first row names its middle click's action and its
    // second none; text_scroll.rml's rows are no controls. RmlUi scrolls after
    // a click until the next one, and while its middle button is held.
    enum class Press : std::uint8_t {
        CLICK,
        HOLD
    };

    struct Case {
        std::string_view page;
        int row = 0;
        Press press = Press::CLICK;
        std::vector<std::string> asked;
        std::string first;
    };

    // One interface takes every case, each page shown afresh in place of the
    // last.
    const std::array<Case, 5> cases{{
        {.page = "focus_scroll.rml", .row = 0, .press = Press::CLICK, .asked = {"list:other"}, .first = "row-0"},
        {.page = "focus_scroll.rml", .row = 1, .press = Press::CLICK, .asked = {}, .first = "row-0"},
        {.page = "focus_scroll.rml", .row = 1, .press = Press::HOLD, .asked = {}, .first = "row-0"},
        {.page = "text_scroll.rml", .row = 1, .press = Press::CLICK, .asked = {}, .first = "text-0"},
        {.page = "text_scroll.rml", .row = 1, .press = Press::HOLD, .asked = {}, .first = "text-0"},
    }};
    for (const auto& [page, row, press, asked, first] : cases) {
        CAPTURE(page, row, press == Press::HOLD);
        must(ui.show("list", page_file(page), PageLayer::MENU));
        lay_out(ui);

        const float on_row = ON_FIRST_ROW_Y + (ROW_HEIGHT * static_cast<float>(row));
        CHECK(
            ui.apply(PointerButtonChanged{.button = PointerButton::MIDDLE, .down = true, .x = ON_ROW_X, .y = on_row}));
        if (press == Press::CLICK) {
            CHECK(ui.apply(
                PointerButtonChanged{.button = PointerButton::MIDDLE, .down = false, .x = ON_ROW_X, .y = on_row}));
        }

        // The pointer goes down the list and rests there a while, as a
        // player's does next: RmlUi's middle-button scroll would follow it.
        constexpr float DOWN_THE_LIST = 120.0F;
        constexpr int FRAMES = 10;
        constexpr std::chrono::milliseconds FRAME_TIME{20};
        CHECK(ui.apply(PointerMoved{.x = ON_ROW_X, .y = on_row + DOWN_THE_LIST}));
        for (int frame = 0; frame < FRAMES; ++frame) {
            std::this_thread::sleep_for(FRAME_TIME);
            lay_out(ui);
        }
        if (press == Press::HOLD) {
            CHECK(ui.apply(PointerButtonChanged{
                .button = PointerButton::MIDDLE, .down = false, .x = ON_ROW_X, .y = on_row + DOWN_THE_LIST}));
        }
        CHECK(ui.take_actions() == asked);

        click(ui, ON_ROW_X, ON_FIRST_ROW_Y);
        CHECK(ui.take_actions() == std::vector<std::string>{first});
    }
}

TEST_CASE("a dialog closing gives the focus back to an element that sets its text then", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("card", PageValues{{"about", std::string()}}));
    must(ui.show("card", page_file("focus_shows.rml"), PageLayer::MENU));
    must(ui.set_value("card", "about", std::string("other")));

    // The dialog takes the focus from the first button, and gives it back as
    // it closes.
    must(ui.show("question", page_file("actions.rml"), PageLayer::DIALOG));
    ui.hide("question");
    lay_out(ui);
    click(ui, ON_FIRST_X, ON_ABOUT_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"first"});
}

TEST_CASE("a row marked focus-lights is lit while a control in it has the focus", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("lights", page_file("focus_lights.rml"), PageLayer::MENU));
    // What Enter asks for after `key`: the button lit then.
    const auto lit_after = [&ui](Key key) {
        lay_out(ui);
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        lay_out(ui);
        press_enter(ui);
        return ui.take_actions();
    };
    using Asked = std::vector<std::string>;

    // Under the first button is nothing while the row isn't lit.
    CHECK(lit_after(Key::DOWN) == Asked{"outside"});
    // With the button in the row lit, the row's lit button shows under it.
    CHECK(lit_after(Key::RIGHT) == Asked{"inside"});
    CHECK(lit_after(Key::DOWN) == Asked{"lit-only"});
    // Off the row, it goes again.
    CHECK(lit_after(Key::UP) == Asked{"outside"});
    CHECK(lit_after(Key::DOWN) == Asked{"outside"});

    // A press on a part of the button in the row: RmlUi focuses the part,
    // and the press gives the focus to the button, but the row stays lit.
    lay_out(ui);
    CHECK(ui.apply(PointerMoved{.x = ON_INSIDE_PART_X, .y = ON_INSIDE_PART_Y}));
    click(ui, ON_INSIDE_PART_X, ON_INSIDE_PART_Y);
    CHECK(ui.take_actions() == Asked{"inside"});
    CHECK(lit_after(Key::DOWN) == Asked{"lit-only"});
}

TEST_CASE("a page class is on every page shown and every page shown after, until it's off", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    // What a click on the page's two buttons in one place asks for: "on"
    // while the page has the class, "off" while it hasn't.
    const auto shows = [&ui] {
        lay_out(ui);
        click(ui, ON_FIRST_X, ON_BUTTON_Y);
        return ui.take_actions();
    };
    using Asked = std::vector<std::string>;

    must(ui.show("page", page_file("page_class.rml"), PageLayer::MENU));
    CHECK(shows() == Asked{"off"});
    ui.set_page_class("lit", true);
    CHECK(shows() == Asked{"on"});
    // Set twice, it's still on.
    ui.set_page_class("lit", true);
    CHECK(shows() == Asked{"on"});

    // A page shown after has it too, and loses it with the others.
    must(ui.show("page", page_file("page_class.rml"), PageLayer::MENU));
    CHECK(shows() == Asked{"on"});
    ui.set_page_class("lit", false);
    CHECK(shows() == Asked{"off"});
    must(ui.show("page", page_file("page_class.rml"), PageLayer::MENU));
    CHECK(shows() == Asked{"off"});
}

TEST_CASE("on a menu the focus follows the mouse, on the HUD it stays where it was", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));

    SECTION("on a menu") {
        must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
        lay_out(ui);
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"second"});

        // Over the button with no action, Enter asks for nothing.
        CHECK(ui.apply(PointerMoved{.x = ON_FIRST_X, .y = ON_PLAIN_Y}));
        press_enter(ui);
        CHECK(ui.take_actions().empty());
    }

    SECTION("on the HUD") {
        must(ui.show("actions", page_file("actions.rml"), PageLayer::HUD));
        lay_out(ui);
        // The page opened without the focus.
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK_FALSE(ui.apply(ENTER_DOWN));
        CHECK(ui.take_actions().empty());

        // A click focuses what it's on, and the mouse moving away leaves it.
        click(ui, ON_FIRST_X, ON_BUTTON_Y);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(ENTER_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }
}

TEST_CASE("on a menu the mouse leaving the button it lit puts the light out until an arrow", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
    lay_out(ui);

    SECTION("off every button nothing has the focus, and an arrow lights the button left") {
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
        press_enter(ui);
        CHECK(ui.take_actions().empty());

        CHECK(ui.apply(DOWN_DOWN));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"second"});
    }

    SECTION("over a mark inside a button the button keeps the focus") {
        CHECK(ui.apply(PointerMoved{.x = ON_FIRST_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(PointerMoved{.x = ON_MARK_X, .y = ON_MARK_Y}));
        CHECK(ui.apply(PointerMoved{.x = ON_FIRST_X, .y = ON_BUTTON_Y}));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }

    SECTION("leaving a button the keys moved the focus from leaves the focus alone") {
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(SHIFT_TAB_DOWN));
        CHECK(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }

    SECTION("with a button lit, an arrow does what it always does") {
        // actions.rml's buttons have no nav, so the arrow moves nothing.
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(DOWN_DOWN));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"second"});
    }
}

TEST_CASE("a click inside a button focuses the button", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));

    SECTION("on a menu Enter then presses it") {
        must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
        lay_out(ui);
        click(ui, ON_MARK_X, ON_MARK_Y);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }

    SECTION("on a menu the mouse leaving it puts the light out, and an arrow lights it again") {
        must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
        lay_out(ui);
        click(ui, ON_MARK_X, ON_MARK_Y);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
        CHECK(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
        press_enter(ui);
        CHECK(ui.take_actions().empty());

        CHECK(ui.apply(DOWN_DOWN));
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }

    SECTION("on the HUD Enter then presses it") {
        must(ui.show("actions", page_file("actions.rml"), PageLayer::HUD));
        lay_out(ui);
        click(ui, ON_MARK_X, ON_MARK_Y);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
        CHECK(ui.apply(ENTER_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }
}

TEST_CASE("the actions work a menu as its keys", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("actions", page_file("actions.rml"), PageLayer::MENU));
    lay_out(ui);

    SECTION("accepting presses the button with the focus") {
        press_action(ui, UIAction::ACCEPT);
        CHECK(ui.take_actions() == std::vector<std::string>{"first"});
    }

    SECTION("a direction lights the button the mouse left") {
        CHECK(ui.apply(PointerMoved{.x = ON_SECOND_X, .y = ON_BUTTON_Y}));
        CHECK(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
        press_action(ui, UIAction::DOWN);
        press_action(ui, UIAction::ACCEPT);
        CHECK(ui.take_actions() == std::vector<std::string>{"second"});
    }
}

TEST_CASE("on the HUD the actions go on to the game", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("actions", page_file("actions.rml"), PageLayer::HUD));
    lay_out(ui);
    // Nothing on the HUD has the focus, so accepting presses nothing.
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::ACCEPT, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::ACCEPT, .down = false}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::DOWN, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::DOWN, .down = false}));
    // Going back, the tabs and the sections are no page's.
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::BACK, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::PREVIOUS_TAB, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::PREVIOUS_SECTION, .down = true}));
    CHECK_FALSE(ui.apply(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}));
    CHECK(ui.take_actions().empty());
}

TEST_CASE("a font file that isn't there is an error", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.load_font(must(base_folder()) / "fonts" / "no-such-font.ttf").has_value());
}

TEST_CASE("a file that isn't a font is an error", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-rmlui-tests");
    const std::filesystem::path file = temp.root() / "not-a-font.ttf";
    std::ofstream(file) << "not a font";
    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.load_font(file).has_value());
}

TEST_CASE("RmlUi's messages reach spdlog at their own level", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    const UI ui = must(UI::create(screen.device, screen.swapchain));
    // NOLINTBEGIN(cppcoreguidelines-pro-type-vararg): RmlUi's log is printf-style
    Rml::Log::Message(Rml::Log::LT_ERROR, "%s", "an error");
    Rml::Log::Message(Rml::Log::LT_WARNING, "%s", "a warning");
    Rml::Log::Message(Rml::Log::LT_INFO, "%s", "a note");
    // NOLINTEND(cppcoreguidelines-pro-type-vararg)

    const std::vector<Logged> expected = {
        {.level = spdlog::level::err, .text = "RmlUi: an error"},
        {.level = spdlog::level::warn, .text = "RmlUi: a warning"},
        {.level = spdlog::level::info, .text = "RmlUi: a note"},
    };
    const std::vector<Logged>& logged = logs.logged();
    REQUIRE(logged.size() >= expected.size());
    CHECK(std::vector(logged.end() - static_cast<std::ptrdiff_t>(expected.size()), logged.end()) == expected);
}

TEST_CASE("the page takes the mouse over its elements, not over the empty page", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("controls", page_file("controls.rml"), PageLayer::HUD));
    lay_out(ui);

    CHECK(ui.apply(PointerMoved{.x = ON_BOX_X, .y = ON_BOX_Y}));
    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_BOX_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_BOX_Y)));
    // The wheel goes on past an element with nothing to scroll.
    CHECK_FALSE(ui.apply(PointerWheel{.y = -1.0F}));
    CHECK(ui.apply(PointerMoved{.x = ON_LIST_X, .y = ON_BOX_Y}));
    CHECK(ui.apply(PointerWheel{.y = -1.0F}));

    CHECK_FALSE(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
    CHECK_FALSE(ui.apply(left_button(true, EMPTY_X, EMPTY_Y)));
    CHECK_FALSE(ui.apply(left_button(false, EMPTY_X, EMPTY_Y)));
    CHECK_FALSE(ui.apply(PointerWheel{.y = -1.0F}));

    // A press lands where it is, with no move before it.
    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_BOX_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_BOX_Y)));
    // The pointer leaving is no page's.
    CHECK_FALSE(ui.apply(PointerLeft{}));
}

TEST_CASE("a text field turns text input on while it has the focus, and takes the text", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("controls", page_file("controls.rml"), PageLayer::HUD));
    lay_out(ui);
    CHECK_FALSE(text_input_active(screen.window.get()));
    CHECK_FALSE(ui.text_field_focused());

    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_FIELD_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_FIELD_Y)));
    CHECK(text_input_active(screen.window.get()));
    CHECK(ui.text_field_focused());
    // z and U+0142, the Polish l with a stroke.
    CHECK(ui.apply(TextTyped{.text = "z\xC5\x82"}));
    CHECK(ui.apply(KeyChanged{.key = Key::BACKSPACE, .down = true}));
    // Its action asks for the text at each change.
    CHECK(ui.take_actions() == std::vector<std::string>{"name:z\xC5\x82", "name:z"});

    // The focus leaves the field for the page.
    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_BOX_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_BOX_Y)));
    CHECK_FALSE(text_input_active(screen.window.get()));
    CHECK_FALSE(ui.text_field_focused());
    CHECK_FALSE(ui.apply(TextTyped{.text = "a"}));

    // A field given the focus takes what is typed after its text.
    CHECK(ui.focus("controls", "named"));
    CHECK(ui.apply(TextTyped{.text = "c"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"named:abc"});

    // One the pointer gives the focus takes it where it was pressed: here
    // before its text.
    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_BOX_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_BOX_Y)));
    CHECK_FALSE(ui.text_field_focused());
    CHECK(ui.apply(left_button(true, ON_NAMED_START_X, ON_NAMED_Y)));
    CHECK(ui.apply(left_button(false, ON_NAMED_START_X, ON_NAMED_Y)));
    CHECK(ui.text_field_focused());
    CHECK(ui.apply(TextTyped{.text = "d"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"named:dabc"});
}

TEST_CASE("a field for text whose page's model gives it new text types on after that text, once asked", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    // With no field focused, there is no caret to place.
    ui.caret_after_text();
    must(ui.add_model("field", {{"text", std::string("ab")}}));
    must(ui.show("field", page_file("bound_field.rml"), PageLayer::MENU));
    lay_out(ui);
    REQUIRE(ui.text_field_focused());
    CHECK(ui.apply(TextTyped{.text = "c"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"text:abc"});

    // RmlUi keeps the caret where it was, after the third character.
    must(ui.set_value("field", "text", std::string("Bramble")));
    ui.caret_after_text();
    lay_out(ui);
    CHECK(ui.apply(TextTyped{.text = "d"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"text:Brambled"});
}

TEST_CASE("Enter in a text field with a send-action sends its text, and the field empties unless it keeps it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("controls", page_file("controls.rml"), PageLayer::HUD));
    lay_out(ui);
    CHECK(ui.apply(left_button(true, ON_BOX_X, ON_FIELD_Y)));
    CHECK(ui.apply(left_button(false, ON_BOX_X, ON_FIELD_Y)));
    CHECK(ui.apply(TextTyped{.text = "hi"}));
    // RmlUi lets the key go on past the field, which the app keeps from
    // the game while a field has the focus.
    std::ignore = ui.apply(ENTER_DOWN);
    std::ignore = ui.apply(ENTER_UP);
    CHECK(ui.take_actions() == std::vector<std::string>{"name:hi", "sent:hi"});
    CHECK(ui.text_field_focused());

    // Empty, it sends nothing.
    std::ignore = ui.apply(ENTER_DOWN);
    std::ignore = ui.apply(ENTER_UP);
    CHECK(ui.take_actions().empty());
    CHECK(ui.apply(TextTyped{.text = "x"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"name:x"});

    // A field with none keeps its text.
    CHECK(ui.focus("controls", "named"));
    std::ignore = ui.apply(ENTER_DOWN);
    std::ignore = ui.apply(ENTER_UP);
    CHECK(ui.apply(TextTyped{.text = "c"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"named:abc"});

    // One with send-keeps sends its text and keeps it, to send again.
    CHECK(ui.focus("controls", "kept"));
    CHECK(ui.apply(TextTyped{.text = "ab"}));
    std::ignore = ui.apply(ENTER_DOWN);
    std::ignore = ui.apply(ENTER_UP);
    CHECK(ui.take_actions() == std::vector<std::string>{"kept:ab", "kept-sent:ab"});
    std::ignore = ui.apply(ENTER_DOWN);
    std::ignore = ui.apply(ENTER_UP);
    CHECK(ui.take_actions() == std::vector<std::string>{"kept-sent:ab"});
    CHECK(ui.apply(TextTyped{.text = "c"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"kept:abc"});
}

TEST_CASE("a page shows its data model's values", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("values", shown_values()));
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    CHECK(click_values(ui) == std::vector<std::string>{"shown", "first", "classed", "label"});
}

TEST_CASE("a value set shows from the pages' next update", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("values", shown_values()));
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    lay_out(ui);

    must(ui.set_value("values", "shown", false));
    must(ui.set_value("values", "named", std::string("second")));
    must(ui.set_value("values", "gone", true));
    must(ui.set_value("values", "label", std::string()));
    CHECK(click_values(ui) == std::vector<std::string>{"second"});

    // A value set as it was changes nothing.
    must(ui.set_value("values", "named", std::string("second")));
    CHECK(click_values(ui) == std::vector<std::string>{"second"});
}

TEST_CASE("a value set shows from a refresh between frames, at the size the last update gave", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("values", shown_values()));
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    lay_out(ui);

    // Before the refresh a click meets the page as it was.
    must(ui.set_value("values", "named", std::string("second")));
    click(ui, ON_NAMED_X, ON_VALUES_Y);
    ui.refresh();
    click(ui, ON_NAMED_X, ON_VALUES_Y);
    click(ui, ON_LABEL_X, ON_LABEL_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"first", "second", "label"});
}

TEST_CASE("a page shown again shows the values its model has now", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("values", shown_values()));
    must(ui.set_value("values", "shown", false));
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    CHECK(click_values(ui) == std::vector<std::string>{"first", "classed", "label"});

    must(ui.set_value("values", "shown", true));
    ui.hide("values");
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    CHECK(click_values(ui) == std::vector<std::string>{"shown", "first", "classed", "label"});
}

TEST_CASE("a data model by a name already made is an error", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.add_model("values", shown_values()));
    CHECK_FALSE(ui.add_model("values", {{"other", true}}).has_value());
    // The model is the one made first.
    CHECK(ui.set_value("values", "shown", false).has_value());
    CHECK_FALSE(ui.set_value("values", "other", false).has_value());
}

TEST_CASE("a value name RmlUi can't read is an error, and makes no model", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    CHECK_FALSE(ui.add_model("values", {{"shown", true}, {"two words", true}}).has_value());
    CHECK_FALSE(ui.set_value("values", "shown", false).has_value());
    // So the name is free again.
    must(ui.add_model("values", shown_values()));
}

TEST_CASE("a value of a model or a name not made, or of another type, is an error and changes nothing", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("values", shown_values()));
    must(ui.show("values", page_file("values.rml"), PageLayer::MENU));
    CHECK_FALSE(ui.set_value("other", "shown", false).has_value());
    CHECK_FALSE(ui.set_value("values", "hidden", false).has_value());
    CHECK_FALSE(ui.set_value("values", "shown", std::string("yes")).has_value());
    CHECK_FALSE(ui.set_value("values", "named", true).has_value());
    CHECK(click_values(ui) == std::vector<std::string>{"shown", "first", "classed", "label"});
}

TEST_CASE("a page shows a row for each of its model's rows", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first"), row("second"), row("third")}}}));
    must(ui.show("rows", page_file("rows.rml"), PageLayer::MENU));
    CHECK(click_rows(ui, 4) == std::vector<std::string>{"first", "second", "third"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("a row's switch shows or hides its element", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first"), row("second", false), row("third")}}}));
    must(ui.show("rows", page_file("rows.rml"), PageLayer::MENU));
    // The third row takes the hidden second's place.
    CHECK(click_rows(ui, 3) == std::vector<std::string>{"first", "third"});
}

TEST_CASE("a list set shows from the pages' next update, shorter or longer", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first"), row("second")}}}));
    must(ui.show("rows", page_file("rows.rml"), PageLayer::MENU));
    lay_out(ui);

    must(ui.set_value("listed", "rows", PageRows{row("only")}));
    CHECK(click_rows(ui, 3) == std::vector<std::string>{"only"});

    must(ui.set_value("listed", "rows", PageRows{row("a"), row("b"), row("c"), row("d")}));
    CHECK(click_rows(ui, 5) == std::vector<std::string>{"a", "b", "c", "d"});

    must(ui.set_value("listed", "rows", PageRows{}));
    CHECK(click_rows(ui, 2).empty());
    CHECK(logs.warnings().empty());
}

TEST_CASE("Enter asks for the action of the row with the focus", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first"), row("second")}}}));
    must(ui.show("rows", page_file("rows.rml"), PageLayer::MENU));
    // A click gives the second row the focus.
    lay_out(ui);
    click(ui, ON_ROW_X, ON_FIRST_ROW_Y + ROW_HEIGHT);
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"second", "second"});
}

TEST_CASE("a row's field the page names and the row lacks is warned of", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first")}}}));
    must(ui.show("rows", page_file("rows_wrong_field.rml"), PageLayer::MENU));
    lay_out(ui);
    const auto warned = [&logs](std::string_view name) {
        return std::ranges::any_of(logs.logged(), [name](const Logged& entry) {
            return entry.level == spdlog::level::warn && entry.text.find(name) != std::string::npos;
        });
    };
    CHECK(warned("missing"));
    CHECK(warned("count"));
}

TEST_CASE("a row past a list's end reads as empty and asks for nothing, without a warning", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first")}}}));
    must(ui.show("rows", page_file("rows_past_end.rml"), PageLayer::MENU));
    // Its action is empty, as its text is, which asks for nothing.
    CHECK(click_rows(ui, 1).empty());
    CHECK(logs.warnings().empty());

    // With a second row, the button is its.
    must(ui.set_value("listed", "rows", PageRows{row("first"), row("second")}));
    CHECK(click_rows(ui, 1) == std::vector<std::string>{"second"});
}

TEST_CASE("a page reads how many rows a list has", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("listed", {{"rows", PageRows{row("first"), row("second"), row("third")}}}));
    must(ui.show("rows", page_file("rows_size.rml"), PageLayer::MENU));
    CHECK(click_rows(ui, 1) == std::vector<std::string>{"3"});

    must(ui.set_value("listed", "rows", PageRows{}));
    CHECK(click_rows(ui, 1) == std::vector<std::string>{"0"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("a row's field by a name RmlUi can't read is an error, and changes nothing", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    const std::string name = GENERATE("two words", "1st", "", "a-b");
    CAPTURE(name);
    CHECK_FALSE(ui.add_model("listed", {{"rows", PageRows{{{name, true}}}}}).has_value());

    // No model was made, so the name is free; and a list set keeps the rule.
    must(ui.add_model("listed", {{"rows", PageRows{row("first")}}}));
    must(ui.show("rows", page_file("rows.rml"), PageLayer::MENU));
    CHECK_FALSE(ui.set_value("listed", "rows", PageRows{{{name, true}}}).has_value());
    CHECK(click_rows(ui, 2) == std::vector<std::string>{"first"});
}

TEST_CASE("a list is no switch or text, and those are no list", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.add_model("listed", {{"rows", PageRows{row("first")}}, {"shown", true}}));
    CHECK_FALSE(ui.set_value("listed", "rows", true).has_value());
    CHECK_FALSE(ui.set_value("listed", "rows", std::string("first")).has_value());
    CHECK_FALSE(ui.set_value("listed", "shown", PageRows{}).has_value());
}

namespace {

// Where sounds.rml puts its buttons and the mark inside the second, the box
// that is off and the mark inside it, and its field.
constexpr float SOUND_PLAIN_X = 45.0F;
constexpr float SOUND_YES_X = 145.0F;
constexpr float SOUND_ODD_X = 245.0F;
constexpr float SOUND_BUTTON_Y = 20.0F;
constexpr float SOUND_MARK_X = 105.0F;
constexpr float SOUND_MARK_Y = 10.0F;
constexpr float SOUND_OFF_X = 45.0F;
constexpr float SOUND_OFF_Y = 80.0F;
constexpr float SOUND_OFF_MARK_X = 5.0F;
constexpr float SOUND_OFF_MARK_Y = 65.0F;
constexpr float SOUND_FIELD_X = 50.0F;
constexpr float SOUND_FIELD_Y = 135.0F;

using Sounds = std::vector<Sound>;

// sounds.rml shown on `layer` and laid out.
UI sounds_page(const Screen& screen, PageLayer layer) {
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("sounds", page_file("sounds.rml"), layer));
    lay_out(ui);
    return ui;
}

// The mouse onto a place, with the hover it makes taken.
void point_at(UI& ui, float x, float y) {
    CHECK(ui.apply(PointerMoved{.x = x, .y = y}));
    std::ignore = ui.take_sounds();
}

}  // namespace

TEST_CASE("a page that opens with its focus asks for no sound", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("the focus coming onto a control asks for a hover, however it was moved", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);

    SECTION("by an arrow, a gamepad's direction and Tab") {
        CHECK(ui.apply(KeyChanged{.key = Key::RIGHT, .down = true}));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
        // Each sound is taken once, and the key let go asks for none.
        CHECK(ui.take_sounds().empty());
        CHECK(ui.apply(KeyChanged{.key = Key::RIGHT, .down = false}));
        CHECK(ui.take_sounds().empty());

        press_action(ui, UIAction::RIGHT);
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});

        CHECK(ui.apply(SHIFT_TAB_DOWN));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
    }

    SECTION("by the mouse") {
        CHECK(ui.apply(PointerMoved{.x = SOUND_YES_X, .y = SOUND_BUTTON_Y}));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
        // On over the same button is no new hover.
        CHECK(ui.apply(PointerMoved{.x = SOUND_YES_X + 5.0F, .y = SOUND_BUTTON_Y}));
        CHECK(ui.take_sounds().empty());

        // Off the buttons no control has the focus, in silence. Back on the
        // same button it sounds again.
        CHECK(ui.apply(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}));
        CHECK(ui.take_sounds().empty());
        CHECK(ui.apply(PointerMoved{.x = SOUND_YES_X, .y = SOUND_BUTTON_Y}));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
    }

    SECTION("by an arrow that lights the button the mouse left") {
        point_at(ui, SOUND_YES_X, SOUND_BUTTON_Y);
        point_at(ui, EMPTY_X, EMPTY_Y);
        CHECK(ui.apply(DOWN_DOWN));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
    }
}

TEST_CASE("a press by a key asks for a click as the key goes down", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);

    // The plain button has the focus.
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    CHECK(ui.apply(ENTER_UP));
    CHECK(ui.take_sounds().empty());

    CHECK(ui.apply(KeyChanged{.key = Key::SPACE, .down = true}));
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    CHECK(ui.apply(KeyChanged{.key = Key::SPACE, .down = false}));

    press_action(ui, UIAction::ACCEPT);
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});

    // Any other key is no press.
    CHECK(ui.apply(KeyChanged{.key = Key::A, .down = true}));
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("a press asks for the sound its element names, or the nearest one around it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);

    SECTION("the left button going down on a mark inside the button") {
        point_at(ui, SOUND_MARK_X, SOUND_MARK_Y);
        CHECK(ui.apply(left_button(true, SOUND_MARK_X, SOUND_MARK_Y)));
        CHECK(ui.take_sounds() == Sounds{Sound::YES});
        CHECK(ui.apply(left_button(false, SOUND_MARK_X, SOUND_MARK_Y)));
        CHECK(ui.take_sounds().empty());
    }

    SECTION("Enter on the button") {
        point_at(ui, SOUND_YES_X, SOUND_BUTTON_Y);
        CHECK(ui.apply(ENTER_DOWN));
        CHECK(ui.take_sounds() == Sounds{Sound::YES});
    }

    SECTION("any other button of the mouse is silent") {
        point_at(ui, SOUND_YES_X, SOUND_BUTTON_Y);
        CHECK(ui.apply(
            PointerButtonChanged{.button = PointerButton::RIGHT, .down = true, .x = SOUND_YES_X, .y = SOUND_BUTTON_Y}));
        CHECK(ui.take_sounds().empty());
    }
}

TEST_CASE("a press on a button the focus wasn't on asks for its hover, then its sound", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    // The HUD's pages open without the focus, and a press there gives it.
    const PageLayer layer = GENERATE(PageLayer::MENU, PageLayer::HUD);
    UI ui = sounds_page(screen, layer);
    CHECK(ui.apply(left_button(true, SOUND_YES_X, SOUND_BUTTON_Y)));
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::YES});
}

TEST_CASE("on the HUD a key presses with its sound, once a press gave the focus", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::HUD);
    CHECK(ui.apply(left_button(true, SOUND_YES_X, SOUND_BUTTON_Y)));
    CHECK(ui.apply(left_button(false, SOUND_YES_X, SOUND_BUTTON_Y)));
    std::ignore = ui.take_sounds();

    std::ignore = ui.apply(ENTER_DOWN);
    CHECK(ui.take_sounds() == Sounds{Sound::YES});
    std::ignore = ui.apply(KeyChanged{.key = Key::SPACE, .down = true});
    CHECK(ui.take_sounds() == Sounds{Sound::YES});
}

TEST_CASE("a press on a control that is off is refused, and one on the page around is silent", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);

    // The box that is off takes no focus, so coming onto it is no hover.
    CHECK(ui.apply(PointerMoved{.x = SOUND_OFF_X, .y = SOUND_OFF_Y}));
    CHECK(ui.take_sounds().empty());
    CHECK(ui.apply(left_button(true, SOUND_OFF_X, SOUND_OFF_Y)));
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});
    CHECK(ui.apply(left_button(false, SOUND_OFF_X, SOUND_OFF_Y)));

    CHECK(ui.apply(left_button(true, SOUND_OFF_MARK_X, SOUND_OFF_MARK_Y)));
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});
    CHECK(ui.apply(left_button(false, SOUND_OFF_MARK_X, SOUND_OFF_MARK_Y)));

    click(ui, EMPTY_X, EMPTY_Y);
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("a sound's name that is none is a warning, and the press is silent", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const CapturedLogs logs;
    UI ui = sounds_page(screen, PageLayer::MENU);
    point_at(ui, SOUND_ODD_X, SOUND_BUTTON_Y);
    CHECK(ui.apply(left_button(true, SOUND_ODD_X, SOUND_BUTTON_Y)));
    CHECK(ui.take_sounds().empty());
    const auto warned = [](const Logged& entry) {
        return entry.level == spdlog::level::warn && entry.text.find("loud") != std::string::npos;
    };
    CHECK(std::ranges::any_of(logs.logged(), warned));
}

TEST_CASE("a field for text is silent: the focus coming onto it, a press on it and Space in it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::MENU);
    click(ui, SOUND_FIELD_X, SOUND_FIELD_Y);
    REQUIRE(ui.text_field_focused());
    CHECK(ui.take_sounds().empty());

    CHECK(ui.apply(KeyChanged{.key = Key::SPACE, .down = true}));
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_sounds().empty());

    // From the field to a button is a hover again.
    CHECK(ui.apply(PointerMoved{.x = SOUND_PLAIN_X, .y = SOUND_BUTTON_Y}));
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
}

namespace {

// Where slider.rml puts its slider, along its middle: near its left end, at
// its middle and near its right end, away from its bar at 40.
constexpr float SLIDER_Y = 10.0F;
constexpr float SLIDER_LEFT_X = 5.0F;
constexpr float SLIDER_MIDDLE_X = 100.0F;
constexpr float SLIDER_RIGHT_X = 195.0F;
constexpr KeyChanged LEFT_DOWN{.key = Key::LEFT, .down = true};
constexpr KeyChanged RIGHT_DOWN{.key = Key::RIGHT, .down = true};

// slider.rml at `level`, shown on a menu and laid out.
UI slider_page(const Screen& screen, std::string_view level) {
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("slider", {{"level", std::string(level)}}));
    must(ui.show("slider", page_file("slider.rml"), PageLayer::MENU));
    lay_out(ui);
    return ui;
}

}  // namespace

TEST_CASE("Left and Right move a slider a step and ask for its action with the value, in silence", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = slider_page(screen, "40");
    CHECK(ui.apply(RIGHT_DOWN));
    CHECK(ui.apply(LEFT_DOWN));
    CHECK(ui.apply(LEFT_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"level:50", "level:40", "level:30"});

    // The same from a gamepad's directions.
    press_action(ui, UIAction::LEFT);
    CHECK(ui.take_actions() == std::vector<std::string>{"level:20"});

    // Enter and Space press nothing on it, and nothing sounds.
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.apply(KeyChanged{.key = Key::SPACE, .down = true}));
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("a slider asks for nothing past its ends, and Up and Down go on to the other controls", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();

    SECTION("at the bottom") {
        UI ui = slider_page(screen, "10");
        CHECK(ui.apply(LEFT_DOWN));
        CHECK(ui.apply(LEFT_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{"level:0"});
    }

    SECTION("at the top, and off it and back") {
        UI ui = slider_page(screen, "90");
        CHECK(ui.apply(RIGHT_DOWN));
        CHECK(ui.apply(RIGHT_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{"level:100"});

        CHECK(ui.apply(DOWN_DOWN));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
        press_enter(ui);
        CHECK(ui.take_actions() == std::vector<std::string>{"below"});
        std::ignore = ui.take_sounds();

        CHECK(ui.apply(KeyChanged{.key = Key::UP, .down = true}));
        CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
        CHECK(ui.apply(LEFT_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{"level:90"});
    }
}

TEST_CASE("a click on a slider's track moves its bar there, in silence, and asks for nothing more", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = slider_page(screen, "40");
    point_at(ui, SLIDER_MIDDLE_X, SLIDER_Y);
    click(ui, SLIDER_MIDDLE_X, SLIDER_Y);
    click(ui, SLIDER_RIGHT_X, SLIDER_Y);
    click(ui, SLIDER_LEFT_X, SLIDER_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"level:50", "level:100", "level:0"});
    CHECK(ui.take_sounds().empty());
}

TEST_CASE(
    "a slider's bar dragged past its end asks for each step it reaches once, in silence, and nothing as it is let go",
    "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // At 40 the bar, 20 wide, is from 72 to 92 on the track's 180 it moves
    // along; past the right end is the page.
    constexpr float BAR_AT_40_X = 82.0F;
    constexpr float PAST_RIGHT_X = 260.0F;
    const Screen screen = hidden_screen();
    UI ui = slider_page(screen, "40");
    point_at(ui, BAR_AT_40_X, SLIDER_Y);
    CHECK(ui.apply(left_button(true, BAR_AT_40_X, SLIDER_Y)));
    for (const float x :
         {BAR_AT_40_X + 1.0F, SLIDER_MIDDLE_X, SLIDER_MIDDLE_X + 1.0F, PAST_RIGHT_X, PAST_RIGHT_X + 10.0F}) {
        CHECK(ui.apply(PointerMoved{.x = x, .y = SLIDER_Y}));
    }

    CHECK(ui.apply(left_button(false, PAST_RIGHT_X + 10.0F, SLIDER_Y)));
    CHECK(ui.take_actions() == std::vector<std::string>{"level:50", "level:100"});
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("a slider is a control, not a field for text: the mouse over it focuses it with a hover", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = slider_page(screen, "40");
    CHECK(ui.apply(DOWN_DOWN));
    std::ignore = ui.take_sounds();

    CHECK(ui.apply(PointerMoved{.x = SLIDER_MIDDLE_X, .y = SLIDER_Y}));
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
    CHECK_FALSE(ui.text_field_focused());
    CHECK_FALSE(text_input_active(screen.window.get()));
    CHECK(ui.apply(RIGHT_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"level:50"});
}

TEST_CASE("a slider's value set by its page's model moves it, and asks for nothing", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = slider_page(screen, "40");
    // Between its steps, it moves to the nearest one.
    must(ui.set_value("slider", "level", std::string("73")));
    ui.refresh();
    CHECK(ui.take_actions().empty());
    CHECK(ui.apply(RIGHT_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"level:80"});
}

TEST_CASE("Left and Right step a stepper with a click, or at its end do nothing, and the focus stays on it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("stepper", page_file("stepper.rml"), PageLayer::MENU));
    lay_out(ui);
    // The page has the class "on-stepper" while an active stepper has focus.
    CHECK(ui.box("stepper", "hint").has_value());

    CHECK(ui.apply(LEFT_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"less"});
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});

    // At its right end, Right asks for nothing and doesn't go on to the
    // button beside it, from the keys or a gamepad.
    CHECK(ui.apply(RIGHT_DOWN));
    press_action(ui, UIAction::RIGHT);
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"stepper"});

    // A control whose bound step attributes are both empty leaves Left and
    // Right to move the focus to the control beside it, and drops "on-stepper".
    REQUIRE(ui.focus("stepper", "inert"));
    lay_out(ui);
    CHECK_FALSE(ui.box("stepper", "hint").has_value());
    std::ignore = ui.take_sounds();
    CHECK(ui.apply(RIGHT_DOWN));
    lay_out(ui);
    CHECK(ui.focused("stepper") == "inert-beside");
    CHECK_FALSE(ui.box("stepper", "hint").has_value());
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
    REQUIRE(ui.focus("stepper", "stepper"));
    lay_out(ui);
    CHECK(ui.box("stepper", "hint").has_value());
}

TEST_CASE("a click on a stepper's arrow asks for its step, and at its end is refused and asks for nothing", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.show("stepper", page_file("stepper.rml"), PageLayer::MENU));
    lay_out(ui);

    click(ui, ON_LESS_ARROW_X, ON_STEPPER_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"less"});
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    click(ui, ON_MORE_ARROW_X, ON_STEPPER_Y);
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});
}

TEST_CASE("F5 or a gamepad's Y asks for the page's extra action once a press, with a click", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("extra", page_file("extra.rml"), PageLayer::MENU));
    lay_out(ui);

    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"page:again"});
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    // Held, it repeats nothing.
    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true, .repeat = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = false}));
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());

    press_action(ui, UIAction::EXTRA);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:again"});
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});

    // Enter still presses the button with the focus.
    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:press"});
}

TEST_CASE("F6 or a gamepad's X asks for the page's alternate action once a press, with its hint's sound", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("extra", page_file("extra.rml"), PageLayer::MENU));
    lay_out(ui);

    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"page:other"});
    CHECK(ui.take_sounds() == Sounds{Sound::YES});
    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = true, .repeat = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = false}));
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());

    press_action(ui, UIAction::ALTERNATE);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:other"});
    CHECK(ui.take_sounds() == Sounds{Sound::YES});
}

TEST_CASE("F7 or a gamepad's Menu asks for the page's menu action once a press, with its hint's sound", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("extra", page_file("extra.rml"), PageLayer::MENU));
    lay_out(ui);

    CHECK(ui.apply(KeyChanged{.key = Key::F7, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"page:start"});
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});
    CHECK(ui.apply(KeyChanged{.key = Key::F7, .down = true, .repeat = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F7, .down = false}));
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());

    press_action(ui, UIAction::MENU);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:start"});
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});
}

TEST_CASE("a click on a foot hint gives the light back to the button the mouse lit before it", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("extra", page_file("extra.rml"), PageLayer::MENU));
    lay_out(ui);

    // Places in extra.rml: the button, and its hints side by side under it.
    constexpr float ON_EXTRA_BUTTON = 20.0F;
    constexpr float HINT_Y = 70.0F;
    const auto [hint_x, action] = GENERATE(table<float, std::string_view>({
        {20.0F, "page:again"},
        {120.0F, "page:other"},
        {220.0F, "page:start"},
    }));
    CHECK(ui.apply(PointerMoved{.x = ON_EXTRA_BUTTON, .y = ON_EXTRA_BUTTON}));
    CHECK(ui.apply(PointerMoved{.x = hint_x, .y = HINT_Y}));
    click(ui, hint_x, HINT_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{std::string(action)});

    press_enter(ui);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:press"});
}

TEST_CASE("in a field for text, F5, F6, F7, Y, X and Menu press only the shown hints marked in-field", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr float ON_EXTRA_FIELD_X = 10.0F;
    constexpr float ON_EXTRA_FIELD_Y = 110.0F;
    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    // On a page whose model hides its hints, even the marked ones press
    // nothing there.
    const bool hidden = GENERATE(false, true);
    must(ui.show("extra", page_file(hidden ? "extra_hidden.rml" : "extra.rml"), PageLayer::MENU));
    lay_out(ui);
    CHECK(ui.apply(left_button(true, ON_EXTRA_FIELD_X, ON_EXTRA_FIELD_Y)));
    CHECK(ui.apply(left_button(false, ON_EXTRA_FIELD_X, ON_EXTRA_FIELD_Y)));
    REQUIRE(ui.text_field_focused());
    std::ignore = ui.take_actions();
    std::ignore = ui.take_sounds();

    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F7, .down = true}));
    press_action(ui, UIAction::EXTRA);
    press_action(ui, UIAction::ALTERNATE);
    press_action(ui, UIAction::MENU);
    if (hidden) {
        CHECK(ui.take_actions().empty());
        CHECK(ui.take_sounds().empty());
    } else {
        // F5 and Y's hint isn't marked: the field keeps them, as they type
        // nothing.
        CHECK(ui.take_actions() == std::vector<std::string>{"page:other", "page:start", "page:other", "page:start"});
        CHECK(ui.take_sounds() == Sounds{Sound::YES, Sound::REFUSED, Sound::YES, Sound::REFUSED});
    }

    // The field keeps the focus, and what is typed goes on into it.
    CHECK(ui.text_field_focused());
    CHECK(ui.apply(TextTyped{.text = "a"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"page:typed:a"});
}

TEST_CASE(
    "X presses the page's alternate hint with its sound, and a right or middle click asks for the control's own "
    "action of that button",
    "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr float MARKED_X = 45.0F;
    constexpr float PLAIN_X = 145.0F;
    constexpr float OFF_X = 245.0F;
    constexpr float BUTTON_Y = 20.0F;
    const auto button_click = [](UI& ui, PointerButton button, float x, float y) {
        CHECK(ui.apply(PointerButtonChanged{.button = button, .down = true, .x = x, .y = y}));
        CHECK(ui.apply(PointerButtonChanged{.button = button, .down = false, .x = x, .y = y}));
    };
    const auto right_click = [&button_click](UI& ui, float x, float y) {
        button_click(ui, PointerButton::RIGHT, x, y);
    };

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.show("alternate", page_file("alternate_click.rml"), PageLayer::MENU));
    lay_out(ui);

    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"page:less"});
    CHECK(ui.take_sounds() == Sounds{Sound::REFUSED});

    // A control with no alternate action takes no right click.
    point_at(ui, PLAIN_X, BUTTON_Y);
    right_click(ui, PLAIN_X, BUTTON_Y);
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());
    CHECK(ui.focused("alternate") == "plain");

    // The control clicked names its action, though another had the focus.
    right_click(ui, MARKED_X, BUTTON_Y);
    CHECK(ui.focused("alternate") == "marked");
    CHECK(ui.take_actions() == std::vector<std::string>{"page:fewer"});
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::CLICK});

    right_click(ui, OFF_X, BUTTON_Y);
    CHECK(ui.focused("alternate") == "off");
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::REFUSED});

    // A middle click asks for the control's middle action, always with a
    // click, and on a control with none, for nothing.
    button_click(ui, PointerButton::MIDDLE, OFF_X, BUTTON_Y);
    CHECK(ui.take_actions() == std::vector<std::string>{"page:other"});
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    button_click(ui, PointerButton::MIDDLE, MARKED_X, BUTTON_Y);
    CHECK(ui.focused("alternate") == "marked");
    CHECK(ui.take_actions() == std::vector<std::string>{"page:other"});
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::CLICK});
    button_click(ui, PointerButton::MIDDLE, PLAIN_X, BUTTON_Y);
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER});
}

TEST_CASE("on a page that names no extra actions, or hides their hints, F5, F6, F7, Y, X and Menu do nothing", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    const bool hidden = GENERATE(false, true);
    UI ui = hidden ? must(UI::create(screen.device, screen.swapchain)) : sounds_page(screen, PageLayer::MENU);
    if (hidden) {
        must(ui.show("extra", page_file("extra_hidden.rml"), PageLayer::MENU));
        lay_out(ui);
    }

    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F6, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::F7, .down = true}));
    press_action(ui, UIAction::EXTRA);
    press_action(ui, UIAction::ALTERNATE);
    press_action(ui, UIAction::MENU);
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds().empty());
}

TEST_CASE("under a page that takes only what it uses, F5, F6 and F7 with no action and every repeat of theirs go on",
          "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = sounds_page(screen, PageLayer::HUD);
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F5, .down = true, .repeat = true}));
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F5, .down = false}));

    ui.hide("sounds");
    must(ui.show("extra", page_file("extra.rml"), PageLayer::HUD));
    lay_out(ui);
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F5, .down = true, .repeat = true}));
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F6, .down = true, .repeat = true}));
    CHECK_FALSE(ui.apply(KeyChanged{.key = Key::F7, .down = true, .repeat = true}));
    CHECK(ui.take_actions().empty());
}

TEST_CASE("action-hint follows the focused control, requires an active action or send-action, and updates target id",
          "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("hints", PageValues{{"action", std::string("go:bound")},
                                          {"label", std::string("Bound label")},
                                          {"hint_id", std::string("bound-hint")},
                                          {"field_send", std::string()}}));
    must(ui.show("action_hint", page_file("action_hint.rml"), PageLayer::MENU));
    lay_out(ui);

    // #first has autofocus, action, action-hint, and action-hint-id.
    CHECK(ui.box("action_hint", "first-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());
    CHECK(shown_words(ui, "action_hint", "first-hint") == "Go first");

    // #second has no action-hint-id: target restores its default id.
    REQUIRE(ui.focus("action_hint", "second"));
    lay_out(ui);
    CHECK_FALSE(ui.box("action_hint", "first-hint").has_value());
    CHECK(ui.box("action_hint", "default-hint").has_value());
    CHECK(shown_words(ui, "action_hint", "default-hint") == "Go second");

    // #bound follows dynamic attribute updates on refresh, and hides when
    // action becomes empty.
    REQUIRE(ui.focus("action_hint", "bound"));
    lay_out(ui);
    CHECK(shown_words(ui, "action_hint", "bound-hint") == "Bound label");

    must(ui.set_value("hints", "label", std::string("Updated label")));
    ui.refresh();
    CHECK(shown_words(ui, "action_hint", "bound-hint") == "Updated label");

    must(ui.set_value("hints", "hint_id", std::string("renamed-hint")));
    ui.refresh();
    CHECK_FALSE(ui.box("action_hint", "bound-hint").has_value());
    CHECK(shown_words(ui, "action_hint", "renamed-hint") == "Updated label");

    must(ui.set_value("hints", "action", std::string()));
    ui.refresh();
    CHECK_FALSE(ui.box("action_hint", "renamed-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());

    must(ui.set_value("hints", "action", std::string("go:bound")));
    ui.refresh();
    CHECK(shown_words(ui, "action_hint", "renamed-hint") == "Updated label");

    // #no-hint has an action but no action-hint: hint hides.
    REQUIRE(ui.focus("action_hint", "no-hint"));
    lay_out(ui);
    CHECK_FALSE(ui.box("action_hint", "bound-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());

    // #field uses send-action rather than action: hint shows while focused.
    REQUIRE(ui.focus("action_hint", "field"));
    lay_out(ui);
    CHECK(shown_words(ui, "action_hint", "send-hint") == "Send text");

    // #action-only-field has per-keystroke `action` and an empty `send-action`:
    // hint stays hidden until `send-action` is active.
    REQUIRE(ui.focus("action_hint", "action-only-field"));
    lay_out(ui);
    CHECK_FALSE(ui.box("action_hint", "field-send-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());

    must(ui.set_value("hints", "field_send", std::string("go:field-send")));
    ui.refresh();
    CHECK(shown_words(ui, "action_hint", "field-send-hint") == "Send field");

    must(ui.set_value("hints", "field_send", std::string()));
    ui.refresh();
    CHECK_FALSE(ui.box("action_hint", "field-send-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());

    // Leaving a hovered button clears the focus and hides the action hint.
    REQUIRE(ui.apply(PointerMoved{.x = 30.0F, .y = 20.0F}));
    lay_out(ui);
    CHECK(shown_words(ui, "action_hint", "first-hint") == "Go first");
    REQUIRE(ui.apply(PointerMoved{.x = 300.0F, .y = 180.0F}));
    lay_out(ui);
    CHECK_FALSE(ui.box("action_hint", "first-hint").has_value());
    CHECK_FALSE(ui.box("action_hint", "default-hint").has_value());
}

TEST_CASE("hint-glyph expands registered caps for keyboard, gamepad, both, and cloned data-for/data-if rows", "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    ui.add_hint_glyph("accept", wh::rmlui::HintGlyph{.pad = "A", .key = "Enter", .both = {}, .round = true});
    ui.add_hint_glyph("step", wh::rmlui::HintGlyph{.pad = {}, .key = {}, .both = "<>", .round = false});
    must(ui.add_model("glyphs",
                      PageValues{{"shown", false},
                                 {"rows", PageRows{{{"name", std::string("One")}}, {{"name", std::string("Two")}}}}}));
    const CapturedLogs logs;
    must(ui.show("hint_glyph", page_file("hint_glyph.rml"), PageLayer::MENU));
    lay_out(ui);

    // Unregistered key logs one warning and renders empty.
    CHECK(std::ranges::count_if(logs.warnings(),
                                [](const Logged& entry) { return entry.text.contains("hint-glyph unknown"); }) == 1);
    CHECK(shown_words(ui, "hint_glyph", "missing") == std::optional<std::string>(""));

    // Keyboard mode shows key-only ("Enter"), plus shared both ("<>"), and
    // data-for clones without duplicating caps.
    CHECK(shown_words(ui, "hint_glyph", "pair") == std::optional<std::string>("Enter"));
    CHECK(shown_words(ui, "hint_glyph", "both") == std::optional<std::string>("<>"));
    CHECK(shown_words(ui, "hint_glyph", "loop") == std::optional<std::string>("Enter One Enter Two"));
    CHECK_FALSE(ui.box("hint_glyph", "conditional").has_value());

    must(ui.set_value("glyphs", "shown", true));
    ui.refresh();
    CHECK(shown_words(ui, "hint_glyph", "conditional") == std::optional<std::string>("Enter"));

    // Gamepad class switches pad-only ("A") on and key-only ("Enter") off.
    ui.set_page_class("pad", true);
    lay_out(ui);
    CHECK(shown_words(ui, "hint_glyph", "pair") == std::optional<std::string>("A"));
    CHECK(shown_words(ui, "hint_glyph", "both") == std::optional<std::string>("<>"));
    CHECK(shown_words(ui, "hint_glyph", "conditional") == std::optional<std::string>("A"));
    CHECK(shown_words(ui, "hint_glyph", "loop") == std::optional<std::string>("A One A Two"));
}

TEST_CASE(
    "action-hint captures a late target's default id and clears or restores around DIALOG without touching OVERLAY",
    "[ui]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-rmlui-action-hint");
    const auto write_page = [&temp](std::string_view name, std::string_view body) {
        const std::filesystem::path path = temp.root() / name;
        std::ofstream(path) << body;
        return path;
    };

    const std::filesystem::path late_page = write_page("late.rml", R"(<rml>
<head><style>
body { width: 100%; height: 100%; margin: 0; font-family: LatoLatin; font-size: 16px; }
.btn { position: absolute; top: 0; width: 60px; height: 40px; tab-index: auto; nav: auto; }
#first { left: 0; }
#second { left: 70px; }
.hint { display: none; position: absolute; left: 0; top: 60px; width: 120px; height: 20px; }
body.on-action-hint .hint { display: block; }
</style></head>
<body data-model="late">
<div id="first" class="btn" action="go:first" action-hint="Go first" action-hint-id="late-active" autofocus=""/>
<div id="second" class="btn" action="go:second" action-hint="Go second"/>
<div id="late-default" class="hint" data-if="show_target" action-hint-target=""><div action-hint-label=""></div></div>
</body>
</rml>)");

    const std::filesystem::path menu_page = write_page("menu.rml", R"(<rml>
<head><style>
body { width: 100%; height: 100%; margin: 0; font-family: LatoLatin; font-size: 16px; }
.btn { position: absolute; top: 0; left: 0; width: 60px; height: 40px; tab-index: auto; nav: auto; }
#menu-on { display: none; position: absolute; left: 0; top: 50px; width: 20px; height: 20px; }
body.on-action-hint #menu-on { display: block; }
.status-hint { display: block; position: absolute; left: 0; top: 80px; width: 120px; height: 20px; }
</style></head>
<body>
<div id="menu-first" class="btn" action="go:menu" action-hint="Go menu" action-hint-id="menu-active-hint" autofocus=""/>
<div id="menu-on"/>
<div id="menu-default-hint" class="status-hint" action-hint-target=""><div action-hint-label=""></div></div>
</body>
</rml>)");

    const std::filesystem::path overlay_page = write_page("overlay.rml", R"(<rml>
<head><style>
body { width: 100%; height: 100%; margin: 0; font-family: LatoLatin; font-size: 16px; }
#ov-btn { position: absolute; top: 0; left: 100px; width: 60px; height: 40px; tab-index: auto; nav: auto; }
</style></head>
<body><div id="ov-btn" class="btn" action="go:ov" action-hint="Overlay"/></body>
</rml>)");

    const std::filesystem::path dialog_page = write_page("dialog.rml", R"(<rml>
<head><style>
body { width: 100%; height: 100%; margin: 0; font-family: LatoLatin; font-size: 16px; }
#dlg-btn { position: absolute; top: 0; left: 200px; width: 60px; height: 40px; tab-index: auto; nav: auto; }
.hint { display: none; position: absolute; left: 200px; top: 80px; width: 120px; height: 20px; }
body.on-action-hint .hint { display: block; }
</style></head>
<body>
<div id="dlg-btn" action="go:dlg" action-hint="Dialog go" action-hint-id="dlg-active-hint" autofocus=""/>
<div id="dlg-default-hint" class="hint" action-hint-target=""><div action-hint-label=""></div></div>
</body>
</rml>)");

    const Screen screen = hidden_screen();
    UI ui = must(UI::create(screen.device, screen.swapchain));
    must(ui.load_font(font_file()));
    must(ui.add_model("late", PageValues{{"show_target", false}}));
    must(ui.show("late", late_page, PageLayer::MENU));
    lay_out(ui);

    CHECK_FALSE(ui.box("late", "late-default").has_value());
    CHECK_FALSE(ui.box("late", "late-active").has_value());

    // Spawning [action-hint-target] after page load still captures its default id.
    must(ui.set_value("late", "show_target", true));
    ui.refresh();
    CHECK(shown_words(ui, "late", "late-active") == "Go first");

    REQUIRE(ui.focus("late", "second"));
    lay_out(ui);
    CHECK_FALSE(ui.box("late", "late-active").has_value());
    CHECK(shown_words(ui, "late", "late-default") == "Go second");

    ui.hide("late");
    must(ui.show("menu", menu_page, PageLayer::MENU));
    lay_out(ui);
    CHECK(ui.box("menu", "menu-on").has_value());
    CHECK_FALSE(ui.box("menu", "menu-default-hint").has_value());
    CHECK(shown_words(ui, "menu", "menu-active-hint") == "Go menu");

    // Showing an OVERLAY leaves the underlying MENU's action-hint untouched.
    must(ui.show("overlay", overlay_page, PageLayer::OVERLAY));
    lay_out(ui);
    CHECK(ui.box("menu", "menu-on").has_value());
    CHECK(shown_words(ui, "menu", "menu-active-hint") == "Go menu");
    ui.hide("overlay");

    // Showing a DIALOG clears MENU's on-action-hint and restores its default id,
    // and hiding DIALOG restores MENU's focus and active action-hint.
    must(ui.show("dialog", dialog_page, PageLayer::DIALOG));
    lay_out(ui);
    CHECK_FALSE(ui.box("menu", "menu-on").has_value());
    CHECK_FALSE(ui.box("menu", "menu-active-hint").has_value());
    CHECK(shown_words(ui, "menu", "menu-default-hint") == "");
    CHECK(shown_words(ui, "dialog", "dlg-active-hint") == "Dialog go");

    ui.hide("dialog");
    lay_out(ui);
    CHECK(ui.box("menu", "menu-on").has_value());
    CHECK_FALSE(ui.box("menu", "menu-default-hint").has_value());
    CHECK(shown_words(ui, "menu", "menu-active-hint") == "Go menu");
}
