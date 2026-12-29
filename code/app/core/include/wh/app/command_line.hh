// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace wh::app {

// What a run was started with: wormhead [--game-dir DIR] [--wormnet
// HOST[:PORT]] [--wormnat HOST[:PORT]] [--no-update-check] [FILE.WAgame], or
// wormhead --version. None of it is saved.
struct CommandLine {
    // A server named for the run, and its port when one is named.
    struct Server {
        bool operator==(const Server&) const = default;

        std::string host;
        std::optional<std::uint16_t> port;
    };

    // main's `argc` and `argv`, program's name first, in UTF-8 as SDL's main gives them.
    [[nodiscard]] static std::expected<CommandLine, std::string> parse(int argc, const char* const argv[]);

    bool operator==(const CommandLine&) const = default;

    // In place of the settings' game folder, for this run.
    std::optional<std::filesystem::path> game_folder;
    // A recorded match to play, from WA or the app.
    std::optional<std::filesystem::path> replay;
    // In place of WormNET's server and of the WormNAT2 proxy, for this run:
    // a WormNET of one's own, or one on this machine to try a game on.
    std::optional<Server> wormnet;
    std::optional<Server> wormnat;
    // Whether the run asks GitHub for a newer release as it starts;
    // --no-update-check keeps it from asking.
    bool update_check = true;
    // Print the version and stop, starting nothing.
    bool version = false;
};

}  // namespace wh::app
