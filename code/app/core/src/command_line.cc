// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/command_line.hh>

#include <wh/utils/utf8.hh>

#include <charconv>
#include <cstdint>
#include <cxxopts.hpp>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

constexpr const char* GAME_DIR = "game-dir";
constexpr const char* WORMNET = "wormnet";
constexpr const char* WORMNAT = "wormnat";
constexpr const char* NO_UPDATE_CHECK = "no-update-check";
constexpr const char* VERSION = "version";
// The file to play, which cxxopts takes as its positional argument.
constexpr const char* REPLAY = "replay";
constexpr const char* USAGE =
    "wormhead [--game-dir DIR] [--wormnet HOST[:PORT]] [--wormnat HOST[:PORT]] [--no-update-check] [FILE.WAgame], or "
    "wormhead --version";

std::unexpected<std::string> refusal(const std::string& reason) {
    return std::unexpected(std::format("{}; the command line is {}", reason, USAGE));
}

// HOST or HOST:PORT, the port 1 to 65535 in decimal digits.
std::optional<CommandLine::Server> server(std::string_view text) {
    const std::size_t colon = text.find(':');
    CommandLine::Server named{.host = std::string(text.substr(0, colon)), .port = std::nullopt};
    if (named.host.empty()) {
        return std::nullopt;
    }

    if (colon == std::string_view::npos) {
        return named;
    }

    const std::string_view digits = text.substr(colon + 1);
    std::uint16_t port = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
    if (digits.empty() || error != std::errc{} || end != digits.data() + digits.size() || port == 0) {
        return std::nullopt;
    }

    named.port = port;
    return named;
}

}  // namespace

std::expected<CommandLine, std::string> CommandLine::parse(int argc, const char* const argv[]) {
    cxxopts::Options options("wormhead");
    options.add_options()(GAME_DIR, "The game's folder, for this run", cxxopts::value<std::string>(), "DIR")(
        WORMNET, "WormNET's server, for this run", cxxopts::value<std::string>(), "HOST[:PORT]")(
        WORMNAT, "The WormNAT2 proxy, for this run", cxxopts::value<std::string>(), "HOST[:PORT]")(
        NO_UPDATE_CHECK, "Don't ask GitHub for a newer release, for this run")(VERSION, "Print the version and stop")(
        REPLAY, "A recorded match to play", cxxopts::value<std::string>(), "FILE.WAgame");
    options.parse_positional(REPLAY);

    // Its errors are exceptions: an unknown option, a missing value.
    cxxopts::ParseResult result;
    try {
        result = options.parse(argc, argv);
    } catch (const cxxopts::exceptions::exception& error) {
        return refusal(error.what());
    }

    // What isn't an option, past the one file, is no argument of ours.
    if (!result.unmatched().empty()) {
        return refusal(std::format("unknown argument {}", result.unmatched().front()));
    }

    CommandLine command_line;
    command_line.version = result[VERSION].as<bool>();
    command_line.update_check = !result[NO_UPDATE_CHECK].as<bool>();
    if (result.count(GAME_DIR) > 1) {
        return refusal(std::format("--{} can be given once", GAME_DIR));
    }

    if (result.count(GAME_DIR) == 1) {
        // An empty folder would stand in for the settings' one and leave the run with none.
        const std::string& folder = result[GAME_DIR].as<std::string>();
        if (folder.empty()) {
            return refusal(std::format("--{} needs a folder", GAME_DIR));
        }

        command_line.game_folder = utils::utf8_path(folder);
    }

    for (const auto& [option, kept] :
         {std::pair{WORMNET, &command_line.wormnet}, std::pair{WORMNAT, &command_line.wormnat}}) {
        if (result.count(option) > 1) {
            return refusal(std::format("--{} can be given once", option));
        }

        if (result.count(option) == 1) {
            *kept = server(result[option].as<std::string>());
            if (!*kept) {
                return refusal(std::format("--{} needs a host, or a host and a port", option));
            }
        }
    }

    if (result.count(REPLAY) > 1) {
        return refusal("one file at a time");
    }

    if (result.count(REPLAY) == 1) {
        command_line.replay = utils::utf8_path(result[REPLAY].as<std::string>());
    }

    return command_line;
}

}  // namespace wh::app
