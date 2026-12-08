// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/match_mark.hh>
#include <pages/version_line.hh>

#include <wh/app/version.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>

#include <support/captured_logs.hh>
#include <support/program_file.hh>
#include <support/shown_words.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::app::MatchMark;
using wh::rmlui::PageLayer;
using wh::rmlui::UI;
using wh::ui::PointerButton;
using wh::ui::PointerButtonChanged;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// An interface on a hidden window, with the version's model.
struct MarkUI {
    MarkUI()
        : window(must(wh::sdl::create_window("wh-app-core-tests", WIDTH, HEIGHT, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain))) {
        must(ui.load_font(must(wh::sdl::base_folder()) / "fonts" / "JetBrainsMono-Bold.ttf"));
        must(wh::app::add_version_model(ui));
    }

    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
};

std::filesystem::path mark_page() { return must(wh::sdl::base_folder()) / "pages" / "match-mark.rml"; }

// The mark's page and its sheets, copied into `folder`, so that a test can take
// the page away once it shows.
std::filesystem::path copy_mark_page(const std::filesystem::path& folder) {
    const std::filesystem::path pages = mark_page().parent_path();
    for (const char* file : {"match-mark.rml", "match-mark.rcss", "base.rcss"}) {
        std::filesystem::copy_file(pages / file, folder / file);
    }

    return folder / "match-mark.rml";
}

// A game folder whose WA.exe has `program`'s bytes.
void put_program(const std::filesystem::path& game, const wh::assets::test::Bytes& program) {
    std::ofstream file(game / "WA.exe", std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(program.data()), static_cast<std::streamsize>(program.size()));
}

// A WA.exe of file version major.minor.build.revision.
wh::assets::test::Bytes program_of_version(std::uint32_t major, std::uint32_t minor, std::uint32_t build,
                                           std::uint32_t revision) {
    return wh::assets::test::program_with_version(
        wh::assets::test::program_version_info((major << 16U) | minor, (build << 16U) | revision));
}

std::optional<std::string> mark_words(const UI& ui) {
    return wh::rmlui::test::shown_words(ui, "match-mark", "match-mark");
}

const std::string WORMHEAD_WORDS = "WORMHEAD " + std::string(wh::app::build_version().number);

}  // namespace

TEST_CASE(
    "the match mark names this build's number and WA.exe's version over the match, lets a click through, and goes "
    "when told",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const wh::testing::TempFolder folder("wh-match-mark");
    const std::filesystem::path page = copy_mark_page(folder.root());
    const wh::testing::TempFolder game("wh-match-mark-game");
    put_program(game.root(), program_of_version(3, 8, 1, 0));
    MarkUI shown;
    MatchMark mark(page);
    mark.follow(shown.ui, true, game.root());
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(mark.shown());
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    CHECK_FALSE(shown.ui.holds_input());
    const std::string words = WORMHEAD_WORDS + " · WA 3.8.1";
    CHECK(mark_words(shown.ui) == words);

    // The website's address, smaller, under the mark and lined up with its
    // right edge. Each line's box is as wide as its words.
    CHECK(wh::rmlui::test::shown_words(shown.ui, "match-mark", "match-website") == "wormhead-dev.github.io");
    const auto found = shown.ui.box("match-mark", "match-mark");
    const auto website_found = shown.ui.box("match-mark", "match-website");
    REQUIRE(found.has_value());
    REQUIRE(website_found.has_value());
    const wh::rmlui::PageBox box = found.value_or(wh::rmlui::PageBox{});
    const wh::rmlui::PageBox website = website_found.value_or(wh::rmlui::PageBox{});
    CHECK(website.top >= box.top + box.height);
    CHECK(website.left + website.width == box.left + box.width);
    CHECK(website.height < box.height);
    CHECK(website.width < box.width);

    // A press on the mark, or on the address, is the match's, not the page's.
    const float on_mark_x = static_cast<float>(box.left) + (static_cast<float>(box.width) / 2.0F);
    const float on_mark_y = static_cast<float>(box.top) + (static_cast<float>(box.height) / 2.0F);
    CHECK_FALSE(shown.ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = on_mark_x, .y = on_mark_y}));
    CHECK_FALSE(shown.ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = on_mark_x, .y = on_mark_y}));
    const float on_website_x = static_cast<float>(website.left) + (static_cast<float>(website.width) / 2.0F);
    const float on_website_y = static_cast<float>(website.top) + (static_cast<float>(website.height) / 2.0F);
    CHECK_FALSE(shown.ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = on_website_x, .y = on_website_y}));
    CHECK_FALSE(shown.ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = on_website_x, .y = on_website_y}));

    // Kept every moment, the page opens once: with its file gone, the mark
    // stays as it is and nothing goes wrong.
    std::filesystem::remove(page);
    mark.follow(shown.ui, true, game.root());
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(mark.shown());
    CHECK(shown.ui.shows(PageLayer::OVERLAY));
    CHECK(mark_words(shown.ui) == words);
    CHECK(logs.warnings().empty());

    mark.follow(shown.ui, false, game.root());
    CHECK_FALSE(mark.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(logs.warnings().empty());
}

TEST_CASE("a match mark whose page doesn't open says so and stays away", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    MarkUI shown;
    MatchMark mark(mark_page().parent_path() / "wh-no-such-page.rml");
    const wh::testing::TempFolder game("wh-match-mark-game");
    mark.follow(shown.ui, true, game.root());
    CHECK_FALSE(mark.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    CHECK_FALSE(logs.warnings().empty());
}

TEST_CASE("the match mark reads WA.exe's version once a folder, and names WORMHEAD alone without one", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    MarkUI shown;
    MatchMark mark(mark_page());
    const auto show = [&](const std::filesystem::path& game) {
        mark.follow(shown.ui, false, game);
        mark.follow(shown.ui, true, game);
        shown.ui.update({.width = WIDTH, .height = HEIGHT});
        return mark_words(shown.ui);
    };

    // A fourth number shows only when it isn't 0.
    const wh::testing::TempFolder older("wh-match-mark-older");
    put_program(older.root(), program_of_version(3, 7, 2, 1));
    CHECK(show(older.root()) == WORMHEAD_WORDS + " · WA 3.7.2.1");

    // Read once a folder: another WA.exe put in its place shows from the
    // next folder on.
    put_program(older.root(), program_of_version(3, 8, 0, 0));
    CHECK(show(older.root()) == WORMHEAD_WORDS + " · WA 3.7.2.1");

    // A folder without WA.exe, and one whose WA.exe has no version.
    const wh::testing::TempFolder empty("wh-match-mark-empty");
    CHECK(show(empty.root()) == WORMHEAD_WORDS);
    const wh::testing::TempFolder unversioned("wh-match-mark-unversioned");
    const std::vector<wh::assets::test::ProgramBitmap> bitmap{{.id = 1, .bytes = {1, 2, 3, 4}}};
    put_program(unversioned.root(), wh::assets::test::program_file(bitmap));
    CHECK(show(unversioned.root()) == WORMHEAD_WORDS);

    CHECK(show(older.root()) == WORMHEAD_WORDS + " · WA 3.8.0");

    // Nothing is read while the mark is hidden: a folder named then is read
    // as the mark shows, with the WA.exe it has by then.
    const wh::testing::TempFolder later("wh-match-mark-later");
    put_program(later.root(), program_of_version(3, 6, 31, 0));
    mark.follow(shown.ui, false, later.root());
    put_program(later.root(), program_of_version(3, 8, 1, 0));
    mark.follow(shown.ui, true, later.root());
    shown.ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(mark_words(shown.ui) == WORMHEAD_WORDS + " · WA 3.8.1");
    CHECK(logs.warnings().empty());
}
