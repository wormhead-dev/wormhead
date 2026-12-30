// SPDX-License-Identifier: GPL-3.0-or-later
#include <bots/bots.hh>

#include <bots/bot.hh>
#include <bots/bot_place.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::app {

void Bots::use(const std::filesystem::path& game_folder, const assets::BuiltinSchemes& builtins) {
    files_ = std::make_shared<const BotFiles>(game_folder, builtins);
}

BotPlace Bots::place(const wormnet::HostedLobby& lobby, std::size_t most_players) const {
    if (lobby.lobby() == nullptr || !match_setup::asks_simultaneous_turns(lobby.lobby()->wormhead_rules())) {
        return BotPlace::TURNS;
    }

    if (lobby.game().status() != wormnet::HostedStatus::OPEN) {
        return BotPlace::CLOSED;
    }

    // A bot on its way takes a player's row and then a team's slot.
    const std::vector<wormnet::LobbyPlayer> players = lobby.players();
    const std::vector<wormnet::LobbyTeamRow> teams = lobby.teams();
    const auto coming = static_cast<std::size_t>(std::ranges::count_if(bots_, [&](const std::unique_ptr<Bot>& bot) {
        return !std::ranges::contains(players, bot->nick(), &wormnet::LobbyPlayer::nick);
    }));
    const auto teamless = static_cast<std::size_t>(std::ranges::count_if(bots_, [&](const std::unique_ptr<Bot>& bot) {
        return !std::ranges::contains(teams, bot->nick(), &wormnet::LobbyTeamRow::owner);
    }));
    const bool room = players.size() + coming < most_players && teams.size() + teamless < protocol::lobby::TEAM_SLOTS;
    return room ? BotPlace::FREE : BotPlace::FULL;
}

std::string Bots::add(const wormnet::HostedLobby& lobby, std::optional<std::string>&& password, std::uint32_t seed,
                      std::uint64_t now_ms) {
    const std::vector<wormnet::LobbyPlayer> players = lobby.players();
    const std::vector<wormnet::LobbyTeamRow> teams = lobby.teams();
    BotOptions options{.nick = {},
                       .team = {},
                       .port = lobby.game().port(),
                       .game_id = std::string(lobby.game().game_id()),
                       .password = std::move(password),
                       .seed = seed};
    const auto taken = [&] {
        return std::ranges::contains(players, options.nick, &wormnet::LobbyPlayer::nick) ||
               std::ranges::contains(teams, options.team, &wormnet::LobbyTeamRow::name) ||
               std::ranges::contains(bots_, options.nick, [](const auto& bot) { return bot->nick(); });
    };
    std::size_t number = 0;
    do {
        options.team = std::format("Bot {}", ++number);
        options.nick = protocol::wormnet::irc::nick_from(options.team);
    } while (taken());

    bots_.push_back(std::make_unique<Bot>(options, files_, now_ms));
    return options.nick;
}

void Bots::follow(const wormnet::HostedLobby& lobby, std::uint64_t now_ms) {
    if (bots_.empty()) {
        return;
    }

    const std::vector<wormnet::LobbyPlayer> players = lobby.players();
    for (const std::unique_ptr<Bot>& bot : bots_) {
        const auto row = std::ranges::find(players, bot->nick(), &wormnet::LobbyPlayer::nick);
        bot->follow(now_ms, row != players.end() && row->ready);
    }

    std::erase_if(bots_, [](const std::unique_ptr<Bot>& bot) { return bot->gone(); });
}

}  // namespace wh::app
