// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/host_game_page.hh>

#include <wh/rmlui/page_values.hh>
#include <wh/sdl/files/folders.hh>

#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

using wh::app::game_name_typed;
using wh::app::host_game_values;
using wh::app::password_typed;
using wh::app::wormnat2_chosen;
using wh::rmlui::PageValues;

TEST_CASE("Host a game shows where the game is hosted, its fields as they were typed, and its WormNAT2 switch",
          "[app]") {
    CHECK(host_game_values(
              {.room = "#AnythingGoes", .name = "Ola's game", .password = "secret", .wormnat2 = true, .port = 17011}) ==
          PageValues{{"room", std::string("#AnythingGoes")},
                     {"local", false},
                     {"name", std::string("Ola's game")},
                     {"password", std::string("secret")},
                     {"wormnat2", true},
                     {"port", std::string("17011")}});
    // With no room the game is on the local network, which the page names.
    CHECK(host_game_values(
              {.room = std::nullopt, .name = "Ola's game", .password = "", .wormnat2 = false, .port = 17011}) ==
          PageValues{{"room", std::string("Local network")},
                     {"local", true},
                     {"name", std::string("Ola's game")},
                     {"password", std::string()},
                     {"wormnat2", false},
                     {"port", std::string("17011")}});
}

TEST_CASE("Host a game's fields say what they hold as they are typed in", "[app]") {
    CHECK(game_name_typed("host:name:Fun") == "Fun");
    CHECK(game_name_typed("host:name:") == "");
    CHECK(game_name_typed("host:name:a:b") == "a:b");
    CHECK_FALSE(game_name_typed("host:password:Fun").has_value());
    CHECK_FALSE(game_name_typed("host:name").has_value());
    CHECK_FALSE(game_name_typed("settings:name:Fun").has_value());

    CHECK(password_typed("host:password:secret") == "secret");
    CHECK(password_typed("host:password:") == "");
    CHECK_FALSE(password_typed("host:name:secret").has_value());
    CHECK_FALSE(password_typed("host:open").has_value());
}

TEST_CASE("Host a game's WormNAT2 switch asks for on or off", "[app]") {
    CHECK(wormnat2_chosen("host:wormnat2:on") == true);
    CHECK(wormnat2_chosen("host:wormnat2:off") == false);
    CHECK_FALSE(wormnat2_chosen("host:wormnat2").has_value());
    CHECK_FALSE(wormnat2_chosen("host:wormnat2:maybe").has_value());
    CHECK_FALSE(wormnat2_chosen("settings:vsync:on").has_value());
}

TEST_CASE("Host a game's card says hosting directly needs an address of its own, not a port the router forwards",
          "[app]") {
    const std::expected<std::filesystem::path, std::string> folder = wh::sdl::base_folder();
    REQUIRE(folder.has_value());
    std::ifstream file(folder.value() / "pages" / "host-game.rml");
    REQUIRE(file);
    std::string direct;
    for (std::string line; std::getline(file, line);) {
        if (line.contains(R"(id="host-about-wormnat2-off")")) {
            direct = line;
        }
    }

    CHECK(direct.contains("It needs an address of its own on the internet"));
    CHECK(direct.contains("Behind a router, only players on your network can reach it."));
    CHECK_FALSE(direct.contains("forward"));
}
