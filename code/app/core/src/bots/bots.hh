// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <bots/bot.hh>
#include <bots/bot_place.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wh::app {

// The bots in the game this machine hosts.
class Bots {
public:
    // They play with the game in `game_folder`, whose built-in schemes are
    // `builtins`.
    void use(const std::filesystem::path& game_folder, const assets::BuiltinSchemes& builtins);

    // Whether one more finds a place in `lobby`, a lobby of WORMHEAD rules
    // that is open and takes `most_players`: the bots on their way count.
    [[nodiscard]] BotPlace place(const wormnet::HostedLobby& lobby, std::size_t most_players) const;
    // One more joins `lobby`, whose password is `password`, named by the
    // first number that nobody there has. `seed` is what it plays by. Its
    // nick.
    std::string add(const wormnet::HostedLobby& lobby, std::optional<std::string>&& password, std::uint32_t seed,
                    std::uint64_t now_ms);

    // Whether any is in, or on its way.
    [[nodiscard]] bool any() const { return !bots_.empty(); }

    // Once a frame, after the update of the `lobby` they are in.
    void follow(const wormnet::HostedLobby& lobby, std::uint64_t now_ms);

    // Every bot goes, as the game closes.
    void clear() { bots_.clear(); }

private:
    std::shared_ptr<const BotFiles> files_;
    // Each where it is: a match and a connection don't move.
    std::vector<std::unique_ptr<Bot>> bots_;
};

}  // namespace wh::app
