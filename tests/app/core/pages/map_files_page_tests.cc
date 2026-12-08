// SPDX-License-Identifier: GPL-3.0-or-later
// The Map editor's window of saved maps and of pictures to import: what it
// shows of each kind, and what its controls' actions ask for.
#include <pages/map_files_page.hh>
#include <pages/map_files_window.hh>

#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/import_picture.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/saved_maps.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::app::map_files_action;
using wh::app::map_files_values;
using wh::app::MapFilesAction;
using wh::app::MapFilesAsk;
using wh::app::MapFilesWindow;
using wh::game::FileNameError;
using wh::game::SavedMapKind;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;

namespace {

PageValue text(std::string_view value) { return PageValue{std::string(value)}; }

MapFilesAction asked(MapFilesAsk ask, std::size_t row = 0) {
    return MapFilesAction{.ask = ask, .row = row, .typed = std::nullopt};
}

MapFilesAction typed(MapFilesAsk ask, std::string name) {
    return MapFilesAction{.ask = ask, .row = 0, .typed = std::move(name)};
}

// A window on the list of the folder Caves: the way up, a folder and a map.
MapFilesWindow in_caves() {
    MapFilesWindow window;
    REQUIRE(window.apply(asked(MapFilesAsk::LOAD)) == MapFilesWindow::Request::LIST);
    window.list({{.kind = SavedMapKind::FOLDER, .name = "Caves"}});
    REQUIRE(window.apply(asked(MapFilesAsk::ROW)) == MapFilesWindow::Request::LIST);
    window.list({{.kind = SavedMapKind::UP, .name = {}},
                 {.kind = SavedMapKind::FOLDER, .name = "Bats"},
                 {.kind = SavedMapKind::MAP, .name = "Deep.LEV"}});
    return window;
}

}  // namespace

TEST_CASE("the saved maps' controls ask for what their actions name", "[app]") {
    const auto [action, wanted] = GENERATE(table<std::string_view, std::optional<MapFilesAction>>({
        {"mapfiles:load", asked(MapFilesAsk::LOAD)},
        {"mapfiles:save-as", asked(MapFilesAsk::SAVE_AS)},
        {"mapfiles:import", asked(MapFilesAsk::IMPORT)},
        {"mapfiles:stretch", asked(MapFilesAsk::STRETCH)},
        {"mapfiles:place", asked(MapFilesAsk::PLACE)},
        {"mapfiles:delete", asked(MapFilesAsk::DELETE)},
        {"mapfiles:delete-file", asked(MapFilesAsk::DELETE_FILE)},
        {"mapfiles:cancel", asked(MapFilesAsk::CANCEL)},
        {"mapfiles:save", asked(MapFilesAsk::SAVE)},
        {"mapfiles:save:Rocks: two", typed(MapFilesAsk::SAVE, "Rocks: two")},
        {"mapfiles:name:Rocks", typed(MapFilesAsk::NAME, "Rocks")},
        {"mapfiles:name:", typed(MapFilesAsk::NAME, "")},
        {"mapfiles:row:12", asked(MapFilesAsk::ROW, 12)},
        {"mapfiles:row:", std::nullopt},
        {"mapfiles:row:1x", std::nullopt},
        {"mapfiles:open", std::nullopt},
        {"mapedit:use", std::nullopt},
    }));
    CAPTURE(action);
    CHECK(map_files_action(action) == wanted);
}

TEST_CASE("a saved map's row is named by its place in the list", "[app]") {
    CHECK(wh::app::saved_map_row_id(0) == "saved-map-0");
    CHECK(wh::app::saved_map_row(wh::app::saved_map_row_id(41)) == std::size_t{41});
    CHECK_FALSE(wh::app::saved_map_row("saved-map-").has_value());
    CHECK_FALSE(wh::app::saved_map_row("saved-map-x").has_value());
    CHECK_FALSE(wh::app::saved_map_row("load-map").has_value());
}

TEST_CASE("the list shows its folder and rows, each going up and down to the next and CANCEL under the last", "[app]") {
    const MapFilesWindow closed;
    CHECK(map_files_values(closed).at("files_window") == text(""));
    CHECK(map_files_values(closed).at("files_empty") == PageValue{true});
    CHECK(map_files_values(closed).at("files_last") == text("none"));

    const MapFilesWindow window = in_caves();
    const wh::rmlui::PageValues values = map_files_values(window);
    CHECK(values.at("files_window") == text("list"));
    CHECK(values.at("files_place") == text("SavedLevels \\ Caves"));
    CHECK(values.at("files_empty") == PageValue{false});
    CHECK(values.at("files_last") == text("#saved-map-2"));
    CHECK(values.at("files_back") == text("Close"));
    const PageRows rows = std::get<PageRows>(values.at("files_rows"));
    REQUIRE(rows.size() == 3);
    CHECK(rows[0] == PageFields{{"id", std::string("saved-map-0")},
                                {"name", std::string("Up a folder")},
                                {"kind", std::string("up")},
                                {"action", std::string("mapfiles:row:0")},
                                {"up", std::string("none")},
                                {"down", std::string("#saved-map-1")}});
    CHECK(rows[1].at("kind") == wh::rmlui::PageField{std::string("folder")});
    CHECK(rows[1].at("name") == wh::rmlui::PageField{std::string("Bats")});
    CHECK(rows[2].at("kind") == wh::rmlui::PageField{std::string("map")});
    CHECK(rows[2].at("up") == wh::rmlui::PageField{std::string("#saved-map-1")});
    CHECK(rows[2].at("down") == wh::rmlui::PageField{std::string("#files-cancel")});
}

TEST_CASE("A on a row opens its folder, goes up, or asks to load its map", "[app]") {
    MapFilesWindow window = in_caves();
    CHECK(window.folder().size() == 1);
    CHECK(window.apply(asked(MapFilesAsk::ROW, 2)) == MapFilesWindow::Request::LOAD);
    CHECK(window.file() == "Deep.LEV");
    CHECK(window.apply(asked(MapFilesAsk::ROW, 1)) == MapFilesWindow::Request::LIST);
    CHECK(window.folder().size() == 2);
    CHECK(window.folder().back() == "Bats");

    // Past the rows, nothing; the way up goes up, but not past the top.
    window.list({{.kind = SavedMapKind::UP, .name = {}}});
    CHECK(window.apply(asked(MapFilesAsk::ROW, 1)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::LIST);
    CHECK(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::LIST);
    CHECK(window.folder().empty());
    CHECK(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);

    // Loaded, the window closes, the box keeps the name, and LOAD opens the
    // list again where it was.
    window.done("Deep.LEV");
    CHECK_FALSE(window.kind().has_value());
    CHECK(window.typed() == "Deep.LEV");
    CHECK(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::LOAD)) == MapFilesWindow::Request::LIST);
    CHECK(window.apply(asked(MapFilesAsk::LOAD)) == MapFilesWindow::Request::NONE);

    // The editor closed, it starts afresh.
    window.reset();
    CHECK(window == MapFilesWindow());
}

TEST_CASE("X asks to delete a map, not a folder, and CANCEL goes back to the list", "[app]") {
    MapFilesWindow window = in_caves();
    CHECK(window.apply(asked(MapFilesAsk::DELETE, 0)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::DELETE, 1)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::DELETE, 3)) == MapFilesWindow::Request::NONE);
    CHECK(window.kind() == MapFilesWindow::Kind::LIST);
    CHECK(window.apply(asked(MapFilesAsk::DELETE_FILE)) == MapFilesWindow::Request::NONE);

    CHECK(window.apply(asked(MapFilesAsk::DELETE, 2)) == MapFilesWindow::Request::NONE);
    CHECK(window.kind() == MapFilesWindow::Kind::DELETE);
    CHECK(map_files_values(window).at("files_delete") == text("Deep.LEV"));
    CHECK(map_files_values(window).at("files_back") == text("Back to the list"));
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK(window.kind() == MapFilesWindow::Kind::LIST);

    CHECK(window.apply(asked(MapFilesAsk::DELETE, 2)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::DELETE_FILE)) == MapFilesWindow::Request::DELETE);
    CHECK(window.file() == "Deep.LEV");
    window.deleted();
    CHECK(window.kind() == MapFilesWindow::Kind::LIST);
    window.deleted();
    CHECK(window.kind() == MapFilesWindow::Kind::LIST);

    // CANCEL on the list closes it.
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.kind().has_value());
}

TEST_CASE("a delete clears the name a load left for Save, as WA.exe's Delete clears the name box", "[app]") {
    MapFilesWindow window = in_caves();
    CHECK(window.apply(asked(MapFilesAsk::ROW, 2)) == MapFilesWindow::Request::LOAD);
    window.done("Deep.LEV");
    CHECK(window.typed() == "Deep.LEV");
    CHECK(window.apply(asked(MapFilesAsk::LOAD)) == MapFilesWindow::Request::LIST);
    CHECK(window.apply(asked(MapFilesAsk::DELETE, 2)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::DELETE_FILE)) == MapFilesWindow::Request::DELETE);
    window.deleted();
    CHECK(window.typed().empty());
}

TEST_CASE("SAVE takes the name typed, says why one can't be a map's, and asks before saving over one", "[app]") {
    MapFilesWindow window;
    CHECK(window.apply(typed(MapFilesAsk::NAME, "Rocks")) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK(window.kind() == MapFilesWindow::Kind::SAVE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::ROW)) == MapFilesWindow::Request::NONE);
    CHECK(map_files_values(window).at("files_note") ==
          text("It goes in the game's SavedLevels folder, where Worms Armageddon finds it too."));

    // An empty name is refused, and the line says why, until the name changes.
    CHECK(window.apply(asked(MapFilesAsk::SAVE)) == MapFilesWindow::Request::NONE);
    CHECK(window.refused() == FileNameError::EMPTY);
    CHECK(map_files_values(window).at("files_note") == text("Type a name first."));
    CHECK(map_files_values(window).at("files_refused") == PageValue{true});
    CHECK(window.apply(typed(MapFilesAsk::NAME, "Rocks.lev")) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.refused().has_value());
    CHECK(window.typed() == "Rocks.lev");

    // Saved already: the window asks, and SAVE again saves over it.
    CHECK(window.apply(asked(MapFilesAsk::SAVE)) == MapFilesWindow::Request::SAVE);
    CHECK(window.file() == "Rocks");
    window.ask_over();
    CHECK(window.asks_over());
    CHECK(map_files_values(window).at("files_note") == text("Rocks.lev is saved already. Save over it?"));
    CHECK(map_files_values(window).at("files_button") == text("SAVE OVER IT"));
    CHECK(map_files_values(window).at("files_hint") == text("Save over it"));
    CHECK(window.apply(typed(MapFilesAsk::SAVE, "Rocks.lev")) == MapFilesWindow::Request::SAVE);
    CHECK(window.asks_over());

    // Another name takes the question back.
    CHECK(window.apply(typed(MapFilesAsk::SAVE, "Cliffs")) == MapFilesWindow::Request::SAVE);
    CHECK_FALSE(window.asks_over());
    window.done(window.typed());
    CHECK_FALSE(window.kind().has_value());
    CHECK(window.typed() == "Cliffs");

    // Asked over while the window doesn't save, nothing changes; CANCEL
    // closes the name's window.
    window.ask_over();
    CHECK_FALSE(window.asks_over());
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.kind().has_value());

    // A question, or a refusal, left by CANCEL is gone when Save opens again.
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE)) == MapFilesWindow::Request::SAVE);
    window.ask_over();
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.asks_over());
    CHECK(map_files_values(window).at("files_button") == text("SAVE"));
    CHECK(window.apply(typed(MapFilesAsk::NAME, "")) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE)) == MapFilesWindow::Request::NONE);
    CHECK(window.refused().has_value());
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.refused().has_value());
}

TEST_CASE("the line under the map's name says why the name can't be a map's", "[app]") {
    const auto [error, line] = GENERATE(table<FileNameError, std::string_view>({
        {FileNameError::EMPTY, "Type a name first."},
        {FileNameError::TOO_LONG, "A name takes 255 characters at most."},
        {FileNameError::CHARACTER, "A name can't hold \\ / : * ? \" < > |."},
        {FileNameError::DEVICE, "Windows keeps that name for a device: choose another."},
        {FileNameError::CODE_PAGE, "This name has a letter the game can't use on this computer."},
    }));
    CHECK(wh::app::map_name_refusal(error) == line);
}

TEST_CASE("Import lists the pictures in User\\Import, and A on one asks to read it", "[app]") {
    MapFilesWindow window;
    CHECK(map_files_values(window).at("files_title") == text("Saved maps"));
    CHECK(map_files_values(window).at("files_none") == text("No saved maps here."));
    REQUIRE(window.apply(asked(MapFilesAsk::IMPORT)) == MapFilesWindow::Request::IMPORT_LIST);
    // Open already, it asks for nothing more, nor do the other windows.
    CHECK(window.apply(asked(MapFilesAsk::IMPORT)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::LOAD)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::SAVE_AS)) == MapFilesWindow::Request::NONE);
    CHECK(map_files_values(window).at("files_none") ==
          text("No pictures here. Put a .bmp, .jpg, .pcx or .tga file in this folder."));

    window.list({{.kind = SavedMapKind::MAP, .name = "Moon.bmp"}, {.kind = SavedMapKind::MAP, .name = "Sun.tga"}});
    const wh::rmlui::PageValues values = map_files_values(window);
    CHECK(values.at("files_window") == text("import"));
    CHECK(values.at("files_title") == text("Pictures to import"));
    CHECK(values.at("files_place") == text("User \\ Import"));
    CHECK(values.at("files_back") == text("Close"));
    CHECK(values.at("files_work") == text(""));
    const PageRows rows = std::get<PageRows>(values.at("files_rows"));
    REQUIRE(rows.size() == 2);
    CHECK(rows[1].at("kind") == wh::rmlui::PageField{std::string("picture")});
    CHECK(rows[1].at("name") == wh::rmlui::PageField{std::string("Sun.tga")});

    // X deletes nothing here; a row past the list asks for nothing.
    CHECK(window.apply(asked(MapFilesAsk::DELETE, 0)) == MapFilesWindow::Request::NONE);
    CHECK(window.kind() == MapFilesWindow::Kind::IMPORT);
    CHECK(window.apply(asked(MapFilesAsk::ROW, 2)) == MapFilesWindow::Request::NONE);
    CHECK(window.work() == MapFilesWindow::Work::NONE);
    CHECK(window.apply(asked(MapFilesAsk::ROW, 1)) == MapFilesWindow::Request::NONE);
    CHECK(window.work() == MapFilesWindow::Work::READ);
    CHECK(window.file() == "Sun.tga");
    CHECK(map_files_values(window).at("files_work") == text("Reading the picture…"));

    // While it works, the window takes no action, not even Back.
    CHECK(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK(window.file() == "Sun.tga");
    CHECK(window.kind() == MapFilesWindow::Kind::IMPORT);

    // Unread, it is back on the list; imported() then changes nothing.
    window.unread();
    CHECK(window.work() == MapFilesWindow::Work::NONE);
    window.imported();
    CHECK(window.kind() == MapFilesWindow::Kind::IMPORT);
    window.picture_read(wh::assets::RgbPicture{.width = 1, .height = 1, .pixels = {{}}});
    CHECK_FALSE(window.picture().has_value());

    // A picture of a map's size is cut as it is, and imported, the window
    // closes.
    REQUIRE(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);
    window.picture_read(wh::assets::RgbPicture{
        .width = wh::assets::CLASSIC_MAP_WIDTH,
        .height = wh::assets::CLASSIC_MAP_HEIGHT,
        .pixels =
            std::vector<wh::assets::Rgb>(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT)});
    CHECK(window.kind() == MapFilesWindow::Kind::IMPORT);
    CHECK(window.work() == MapFilesWindow::Work::CUT);
    CHECK(window.fit_size() == wh::assets::ImportSize::EXACT);
    CHECK(window.picture().has_value());
    CHECK(map_files_values(window).at("files_work") == text("Cutting the picture's colours to 64…"));
    window.unread();
    CHECK(window.work() == MapFilesWindow::Work::CUT);
    window.imported();
    CHECK_FALSE(window.kind().has_value());
    CHECK(window.work() == MapFilesWindow::Work::NONE);
    CHECK_FALSE(window.picture().has_value());

    // CANCEL closes the list.
    REQUIRE(window.apply(asked(MapFilesAsk::IMPORT)) == MapFilesWindow::Request::IMPORT_LIST);
    CHECK(window.apply(asked(MapFilesAsk::CANCEL)) == MapFilesWindow::Request::NONE);
    CHECK_FALSE(window.kind().has_value());
}

TEST_CASE(
    "the question of fit stretches or centres a smaller picture, shrinks or crops a larger one, and back "
    "centres or crops",
    "[app]") {
    const auto asking = [](std::uint32_t width, std::uint32_t height) {
        MapFilesWindow window;
        REQUIRE(window.apply(asked(MapFilesAsk::IMPORT)) == MapFilesWindow::Request::IMPORT_LIST);
        window.list({{.kind = SavedMapKind::MAP, .name = "Moon.bmp"}});
        REQUIRE(window.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);
        // Off the question, the answers ask for nothing.
        CHECK(window.apply(asked(MapFilesAsk::STRETCH)) == MapFilesWindow::Request::NONE);
        window.picture_read(wh::assets::RgbPicture{
            .width = width, .height = height, .pixels = std::vector<wh::assets::Rgb>(std::size_t{width} * height)});
        REQUIRE(window.kind() == MapFilesWindow::Kind::FIT);
        REQUIRE(window.work() == MapFilesWindow::Work::NONE);
        REQUIRE(window.picture().has_value());
        CHECK(window.picture()->width == width);
        return window;
    };

    const auto answered = [&asking](MapFilesAsk ask) {
        MapFilesWindow window = asking(2, 2);
        CHECK(window.apply(asked(ask)) == MapFilesWindow::Request::NONE);
        CHECK(window.work() == MapFilesWindow::Work::CUT);
        CHECK(window.kind() == MapFilesWindow::Kind::FIT);
        // Once answered, the window waits on the cut.
        CHECK(window.apply(asked(MapFilesAsk::STRETCH)) == MapFilesWindow::Request::NONE);
        CHECK(map_files_values(window).at("files_work") == text("Cutting the picture's colours to 64…"));
        return window.fit();
    };

    MapFilesWindow smaller = asking(2, 2);
    CHECK(smaller.fit_size() == wh::assets::ImportSize::SMALLER);
    const wh::rmlui::PageValues values = map_files_values(smaller);
    CHECK(values.at("files_window") == text("fit"));
    CHECK(values.at("files_question") ==
          text("The picture is smaller than a map, 1920 x 696. Stretch it to fill the map, or centre it?"));
    CHECK(values.at("files_stretch") == text("STRETCH"));
    CHECK(values.at("files_centre") == text("CENTRE"));
    CHECK(values.at("files_back") == text("Centre"));
    CHECK(values.at("files_work") == text(""));
    // A row of the list behind asks for nothing.
    CHECK(smaller.apply(asked(MapFilesAsk::ROW, 0)) == MapFilesWindow::Request::NONE);
    CHECK(smaller.work() == MapFilesWindow::Work::NONE);
    CHECK(answered(MapFilesAsk::STRETCH) == wh::assets::ImportFit::STRETCH);
    CHECK(answered(MapFilesAsk::PLACE) == wh::assets::ImportFit::PLACE);
    // Back has no way out, as Escape has none in WA.exe's question: it
    // centres.
    CHECK(answered(MapFilesAsk::CANCEL) == wh::assets::ImportFit::PLACE);

    // A picture read while the window shows no list is dropped.
    smaller.reset();
    smaller.picture_read(wh::assets::RgbPicture{.width = 1, .height = 1, .pixels = {{}}});
    CHECK_FALSE(smaller.picture().has_value());

    const MapFilesWindow larger = asking(wh::assets::CLASSIC_MAP_WIDTH + 1, 1);
    CHECK(larger.fit_size() == wh::assets::ImportSize::LARGER);
    const wh::rmlui::PageValues larger_values = map_files_values(larger);
    CHECK(larger_values.at("files_question") ==
          text("The picture is larger than a map, 1920 x 696. Shrink it to fit, or crop it to its middle?"));
    CHECK(larger_values.at("files_stretch") == text("SHRINK"));
    CHECK(larger_values.at("files_centre") == text("CROP"));
    CHECK(larger_values.at("files_back") == text("Crop"));
}
