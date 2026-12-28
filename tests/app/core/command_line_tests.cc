// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/command_line.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

using wh::app::CommandLine;

namespace {

// What main gets: the program's name, then the arguments.
std::expected<CommandLine, std::string> parse(std::initializer_list<const char*> arguments) {
    std::vector<const char*> argv{"wormhead"};
    argv.insert(argv.end(), arguments.begin(), arguments.end());
    return CommandLine::parse(static_cast<int>(argv.size()), argv.data());
}

CommandLine parsed(std::initializer_list<const char*> arguments) { return parse(arguments).value(); }

bool refused(std::initializer_list<const char*> arguments) { return !parse(arguments).has_value(); }

}  // namespace

TEST_CASE("no arguments leave the game folder to the settings", "[app]") { CHECK(parsed({}) == CommandLine{}); }

TEST_CASE("the folder after --game-dir is the game folder, in UTF-8", "[app]") {
    CHECK(parsed({"--game-dir", "C:\\Games\\WA"}).game_folder == std::filesystem::path("C:\\Games\\WA"));
    CHECK(parsed({"--game-dir=C:\\Games\\WA"}).game_folder == std::filesystem::path("C:\\Games\\WA"));
    CHECK(parsed({"--game-dir", "Gry \xC5\x82"}).game_folder == std::filesystem::path(u8"Gry \u0142"));
}

TEST_CASE("a file to play is the replay, in UTF-8, before or after the game folder", "[app]") {
    CHECK(parsed({"match.WAgame"}).replay == std::filesystem::path("match.WAgame"));
    CHECK(parsed({"Mecz \xC5\x82.WAgame"}).replay == std::filesystem::path(u8"Mecz \u0142.WAgame"));

    const CommandLine both{.game_folder = std::filesystem::path("WA"),
                           .replay = std::filesystem::path("a.WAgame"),
                           .wormnet = std::nullopt,
                           .wormnat = std::nullopt,
                           .version = false};
    CHECK(parsed({"a.WAgame", "--game-dir", "WA"}) == both);
    CHECK(parsed({"--game-dir", "WA", "a.WAgame"}) == both);
}

TEST_CASE("a run asks for the version with --version, alone or with other arguments", "[app]") {
    CHECK_FALSE(parsed({}).version);
    CHECK(parsed({"--version"}).version);
    CHECK(parsed({"--game-dir", "WA", "--version"}).version);
    CHECK_FALSE(parsed({"--version=false"}).version);
}

TEST_CASE("a run asks GitHub for a newer release unless --no-update-check says not to", "[app]") {
    CHECK(parsed({}).update_check);
    CHECK_FALSE(parsed({"--no-update-check"}).update_check);
    CHECK_FALSE(parsed({"--game-dir", "WA", "--no-update-check", "a.WAgame"}).update_check);
    CHECK(refused({"--no-update-check=sometimes"}));
}

TEST_CASE("an unknown option, --game-dir without a folder or a second file is refused", "[app]") {
    CHECK(refused({"--game"}));
    CHECK(refused({"-x", "a.WAgame"}));
    CHECK(refused({"--game-dir"}));
    CHECK(refused({"--game-dir", "C:\\Games\\WA", "--fullscreen"}));
    CHECK(refused({"a.WAgame", "b.WAgame"}));
    CHECK(refused({"--replay", "a.WAgame", "--replay", "b.WAgame"}));
}

TEST_CASE("an empty or a second --game-dir is refused", "[app]") {
    CHECK(refused({"--game-dir", ""}));
    CHECK(refused({"--game-dir=", "--game-dir", "C:\\Games\\WA"}));
    CHECK(refused({"--game-dir", "C:\\Games\\WA", "--game-dir", "D:\\WA"}));
}

TEST_CASE("the options --wormnet and --wormnat name the servers of the run, with a port or without", "[app]") {
    using Server = CommandLine::Server;
    CHECK(parsed({"--wormnet", "127.0.0.1:8080"}).wormnet == Server{.host = "127.0.0.1", .port = std::uint16_t{8080}});
    CHECK(parsed({"--wormnet=wormnet.example"}).wormnet == Server{.host = "wormnet.example", .port = std::nullopt});
    CHECK(parsed({"--wormnat", "localhost:65535"}).wormnat ==
          Server{.host = "localhost", .port = std::uint16_t{65535}});
    CHECK(parsed({"--wormnat", "proxy.example"}).wormnat == Server{.host = "proxy.example", .port = std::nullopt});

    const CommandLine both = parsed({"--wormnat", "127.0.0.1:9301", "a.WAgame", "--wormnet", "127.0.0.1:80"});
    CHECK(both.wormnet == Server{.host = "127.0.0.1", .port = std::uint16_t{80}});
    CHECK(both.wormnat == Server{.host = "127.0.0.1", .port = std::uint16_t{9301}});
    CHECK(both.replay == std::filesystem::path("a.WAgame"));
    CHECK_FALSE(parsed({"--wormnet", "127.0.0.1"}).wormnat.has_value());
}

TEST_CASE("a server with no host, a port that isn't 1 to 65535, or named twice is refused", "[app]") {
    for (const char* option : {"--wormnet", "--wormnat"}) {
        CAPTURE(option);
        CHECK(refused({option}));
        CHECK(refused({option, ""}));
        CHECK(refused({option, ":80"}));
        CHECK(refused({option, "127.0.0.1:"}));
        CHECK(refused({option, "127.0.0.1:0"}));
        CHECK(refused({option, "127.0.0.1:65536"}));
        CHECK(refused({option, "127.0.0.1:-1"}));
        CHECK(refused({option, "127.0.0.1:+80"}));
        CHECK(refused({option, "127.0.0.1:80x"}));
        CHECK(refused({option, "a:b:80"}));
        CHECK(refused({option, "127.0.0.1", option, "127.0.0.2"}));
    }

    CHECK(parse({"--wormnet", "a", "--wormnet", "b"}).error().contains("--wormnet can be given once"));
    CHECK(parse({"--wormnat", ":1"}).error().contains("--wormnat needs a host, or a host and a port"));
}

TEST_CASE("a refusal says what the command line is", "[app]") {
    CHECK(parse({"--game"})
              .error()
              .contains("wormhead [--game-dir DIR] [--wormnet HOST[:PORT]] [--wormnat HOST[:PORT]] "
                        "[--no-update-check] [FILE.WAgame]"));
    CHECK(parse({"a.WAgame", "b.WAgame"}).error().contains("unknown argument b.WAgame"));
}
