// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::frontend: the team editor's fanfare and speech previews and the
// front end's level.
#include <wh/audio/frontend/previews.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace wh::audio::frontend;

TEST_CASE("a country's fanfare, Simple outside 1-49", "[previews]") {
    CHECK(fanfare_path(0) == "user\\Fanfare\\Simple.wav");
    CHECK(fanfare_path(50) == "user\\Fanfare\\Simple.wav");
    CHECK(fanfare_path(1).starts_with("user\\Fanfare\\"));
    CHECK(fanfare_path(1).ends_with(".wav"));
}

TEST_CASE("the speech preview lists the folder's non-empty files by name, at most 57", "[previews]") {
    const std::vector<ListedFile> listed{{.name = "Hello.wav", .directory = false, .size = 10},
                                         {.name = "empty.wav", .directory = false, .size = 0},
                                         {.name = "sub.wav", .directory = true, .size = 10},
                                         {.name = "Bye.Bye.wav", .directory = false, .size = 1},
                                         {.name = "noext", .directory = false, .size = 1}};
    CHECK(speech_preview_names(listed) == std::vector<std::string>{"Hello", "Bye.Bye", "noext"});
    std::vector<ListedFile> many(70, ListedFile{.name = "x.wav", .directory = false, .size = 1});
    CHECK(speech_preview_names(many).size() == SPEECH_PREVIEW_LIMIT);
}

TEST_CASE("the speech preview picks by the draw, without one for a single name", "[previews]") {
    const std::vector<std::string> names{"Hello", "Bye", "Ouch"};
    CHECK(speech_preview_path("English", names, 4) == "user\\speech\\English\\Bye.wav");
    CHECK(speech_preview_path("English", std::vector<std::string>{"Only"}, 4) == "user\\speech\\English\\Only.wav");
    CHECK(speech_preview_path("English", {}, 4).empty());
}

TEST_CASE("the front end's level follows its effects percentage", "[previews]") {
    CHECK(frontend_level(100) == 0);
    CHECK(frontend_level(50) == -1000);
    CHECK(frontend_level(0) == -10000);
    CHECK(frontend_level(-5) == -10000);
    CHECK(frontend_level(500) == 0);
    CHECK(frontend_level(1) == -10000);  // 64 / 100 rounds down to nothing
    CHECK(frontend_level(2) == -6000);
}
