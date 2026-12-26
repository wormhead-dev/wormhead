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
using wh::app::host_rules_chosen;
using wh::app::password_typed;
using wh::app::turn_mode_chosen;
using wh::app::wormnat2_chosen;
using wh::assets::WormheadTurnMode;
using wh::rmlui::PageValues;

TEST_CASE("Host a game shows where the game is hosted, its fields as they were typed, and its WormNAT2 switch",
          "[app]") {
    CHECK(host_game_values({.room = "#AnythingGoes",
                            .name = "Ola's game",
                            .password = "secret",
                            .wormnat2 = true,
                            .port = 17011,
                            .opening = std::nullopt}) == PageValues{{"room", std::string("#AnythingGoes")},
                                                                    {"local", false},
                                                                    {"name", std::string("Ola's game")},
                                                                    {"password", std::string("secret")},
                                                                    {"wormnat2", true},
                                                                    {"port", std::string("17011")},
                                                                    {"wormhead_rules", false},
                                                                    {"turn_mode_simultaneous", true},
                                                                    {"opening", false},
                                                                    {"opening_name", std::string()},
                                                                    {"opening_status", std::string()}});
    // With no room the game is on the local network, which the page names.
    CHECK(host_game_values({.room = std::nullopt,
                            .name = "Ola's game",
                            .password = "",
                            .wormnat2 = false,
                            .port = 17011,
                            .wormhead_rules = true,
                            .turn_mode = WormheadTurnMode::SEQUENTIAL,
                            .opening = std::nullopt}) == PageValues{{"room", std::string("Local network")},
                                                                    {"local", true},
                                                                    {"name", std::string("Ola's game")},
                                                                    {"password", std::string()},
                                                                    {"wormnat2", false},
                                                                    {"port", std::string("17011")},
                                                                    {"wormhead_rules", true},
                                                                    {"turn_mode_simultaneous", false},
                                                                    {"opening", false},
                                                                    {"opening_name", std::string()},
                                                                    {"opening_status", std::string()}});
}

TEST_CASE("Host a game's opening values reflect whether the game is connecting or already finished", "[app]") {
    using wh::app::HostOpening;
    using wh::wormnet::HostedStatus;

    const PageValues proxy =
        host_game_values({.room = "#AnythingGoes",
                          .name = "Ola's game",
                          .password = "",
                          .wormnat2 = true,
                          .port = 17011,
                          .opening = HostOpening{.name = "Custom name", .status = HostedStatus::REACHING_PROXY}});
    CHECK(std::get<bool>(proxy.at("opening")));
    CHECK(std::get<std::string>(proxy.at("opening_name")) == "Custom name");
    CHECK(std::get<std::string>(proxy.at("opening_status")) == "Reaching the WormNAT2 proxy…");

    const PageValues listing =
        host_game_values({.room = "#AnythingGoes",
                          .name = "Ola's game",
                          .password = "",
                          .wormnat2 = true,
                          .port = 17011,
                          .opening = HostOpening{.name = "Custom name", .status = HostedStatus::LISTING}});
    CHECK(std::get<bool>(listing.at("opening")));
    CHECK(std::get<std::string>(listing.at("opening_name")) == "Custom name");
    CHECK(std::get<std::string>(listing.at("opening_status")) == "Listing the game in #AnythingGoes…");

    const PageValues local_listing =
        host_game_values({.room = std::nullopt,
                          .name = "Ola's game",
                          .password = "",
                          .wormnat2 = false,
                          .port = 17011,
                          .opening = HostOpening{.name = "Custom name", .status = HostedStatus::LISTING}});
    CHECK(std::get<bool>(local_listing.at("opening")));
    CHECK(std::get<std::string>(local_listing.at("opening_name")) == "Custom name");
    CHECK(std::get<std::string>(local_listing.at("opening_status")) == "Listing the game…");

    for (const HostedStatus done : {HostedStatus::OPEN, HostedStatus::FAILED, HostedStatus::CLOSED}) {
        const PageValues values = host_game_values({.room = "#AnythingGoes",
                                                    .name = "Ola's game",
                                                    .password = "",
                                                    .wormnat2 = true,
                                                    .port = 17011,
                                                    .opening = HostOpening{.name = "Custom name", .status = done}});
        CHECK_FALSE(std::get<bool>(values.at("opening")));
        CHECK(std::get<std::string>(values.at("opening_name")).empty());
        CHECK(std::get<std::string>(values.at("opening_status")).empty());
    }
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

TEST_CASE("Host a game's Rules and Turn mode switches parse their actions", "[app]") {
    CHECK(host_rules_chosen("host:rules:wa") == false);
    CHECK(host_rules_chosen("host:rules:wormhead") == true);
    CHECK_FALSE(host_rules_chosen("host:rules").has_value());
    CHECK_FALSE(host_rules_chosen("host:rules:other").has_value());
    CHECK_FALSE(host_rules_chosen("host:turn-mode:simultaneous").has_value());

    CHECK(turn_mode_chosen("host:turn-mode:sequential") == WormheadTurnMode::SEQUENTIAL);
    CHECK(turn_mode_chosen("host:turn-mode:simultaneous") == WormheadTurnMode::SIMULTANEOUS);
    CHECK_FALSE(turn_mode_chosen("host:turn-mode").has_value());
    CHECK_FALSE(turn_mode_chosen("host:turn-mode:other").has_value());
    CHECK_FALSE(turn_mode_chosen("host:rules:wormhead").has_value());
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
