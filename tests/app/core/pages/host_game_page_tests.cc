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
using wh::app::host_mode_chosen;
using wh::app::host_mode_key;
using wh::app::host_mode_name;
using wh::app::host_zone_chosen;
using wh::app::HostMode;
using wh::app::password_typed;
using wh::app::wormnat2_chosen;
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
                                                                    {"opening", false},
                                                                    {"opening_name", std::string()},
                                                                    {"opening_status", std::string()},
                                                                    {"mode", std::string("Turn by turn")},
                                                                    {"mode_less", std::string()},
                                                                    {"mode_more", std::string("host:mode:race")},
                                                                    {"mode_next", std::string("host:mode:race")},
                                                                    {"zone", false}});
    // With no room the game is on the local network, which the page names.
    CHECK(host_game_values({.room = std::nullopt,
                            .name = "Ola's game",
                            .password = "",
                            .wormnat2 = false,
                            .port = 17011,
                            .opening = std::nullopt}) == PageValues{{"room", std::string("Local network")},
                                                                    {"local", true},
                                                                    {"name", std::string("Ola's game")},
                                                                    {"password", std::string()},
                                                                    {"wormnat2", false},
                                                                    {"port", std::string("17011")},
                                                                    {"opening", false},
                                                                    {"opening_name", std::string()},
                                                                    {"opening_status", std::string()},
                                                                    {"mode", std::string("Turn by turn")},
                                                                    {"mode_less", std::string()},
                                                                    {"mode_more", std::string("host:mode:race")},
                                                                    {"mode_next", std::string("host:mode:race")},
                                                                    {"zone", false}});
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

TEST_CASE(
    "Host a game's Mode stepper steps through the three ways a turn is played, and a press from the last goes "
    "round",
    "[app]") {
    using enum HostMode;
    CHECK(host_mode_name(TURN_BY_TURN) == "Turn by turn");
    CHECK(host_mode_name(RACE) == "Race");
    CHECK(host_mode_name(BATTLE_ROYALE_B) == "Battle royale B");

    const auto values = [](HostMode mode) {
        wh::app::HostGameShown shown{};
        shown.mode = mode;
        return host_game_values(shown);
    };
    const auto shown = [&](HostMode mode) { return values(mode).at("mode"); };
    CHECK(shown(TURN_BY_TURN) == wh::rmlui::PageValue{std::string("Turn by turn")});
    CHECK(shown(RACE) == wh::rmlui::PageValue{std::string("Race")});
    CHECK(shown(BATTLE_ROYALE_B) == wh::rmlui::PageValue{std::string("Battle royale B")});

    for (const HostMode mode : wh::app::HOST_MODES) {
        const PageValues page = values(mode);
        const auto next = std::get<std::string>(page.at("mode_next"));
        CAPTURE(next);
        const std::optional<HostMode> chosen = host_mode_chosen(next);
        REQUIRE(chosen.has_value());
        CHECK(chosen != mode);
    }

    CHECK(host_mode_chosen("host:mode:turn") == TURN_BY_TURN);
    CHECK(host_mode_chosen("host:mode:race") == RACE);
    CHECK_FALSE(host_mode_chosen("host:mode:battle-a").has_value());
    CHECK(host_mode_chosen("host:mode:battle-b") == BATTLE_ROYALE_B);
    CHECK_FALSE(host_mode_chosen("host:mode:").has_value());
    CHECK_FALSE(host_mode_chosen("host:mode:other").has_value());
    CHECK_FALSE(host_mode_chosen("host:zone:on").has_value());
    CHECK(host_mode_key(TURN_BY_TURN) == "turn");
    CHECK(host_mode_key(RACE) == "race");
    CHECK(host_mode_key(BATTLE_ROYALE_B) == "battle-b");
    CHECK(host_mode_chosen(std::get<std::string>(values(TURN_BY_TURN).at("mode_next"))) == RACE);
    CHECK(host_mode_chosen(std::get<std::string>(values(RACE).at("mode_next"))) == BATTLE_ROYALE_B);
    CHECK(host_mode_chosen(std::get<std::string>(values(BATTLE_ROYALE_B).at("mode_next"))) == TURN_BY_TURN);
}

TEST_CASE("Host a game's Zone switch asks for on or off", "[app]") {
    CHECK(host_zone_chosen("host:zone:on") == true);
    CHECK(host_zone_chosen("host:zone:off") == false);
    CHECK_FALSE(host_zone_chosen("host:zone").has_value());
    CHECK_FALSE(host_zone_chosen("host:zone:maybe").has_value());
    CHECK_FALSE(host_zone_chosen("host:mode:race").has_value());
    wh::app::HostGameShown shown{};
    shown.zone = true;
    CHECK(host_game_values(shown).at("zone") == wh::rmlui::PageValue{true});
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
