// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <bots/bot_chance.hh>
#include <bots/bot_hands.hh>
#include <online/game_schemes.hh>
#include <online/online_match.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>
#include <wh/utils/background.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace wh::app {

// The game's files the bots play with, read by the threads that set their
// matches up too.
struct BotFiles {
    BotFiles(const std::filesystem::path& folder, const assets::BuiltinSchemes& of_game)
        : game_folder(folder)
        , builtins(of_game)
        , schemes(of_game) {}

    std::filesystem::path game_folder;
    assets::BuiltinSchemes builtins;
    // The same built-ins, as a lobby takes them.
    GameSchemes schemes;
};

// Where a bot joins the game this machine hosts, and as whom.
struct BotOptions {
    // Its nick, and its team's name.
    std::string nick;
    std::string team;
    // The game's port, its id as a join names it, and its password.
    std::uint16_t port = 0;
    std::string game_id;
    std::optional<std::string> password;
    // What its worms' names and its turns are drawn from.
    std::uint32_t seed = 0;
};

// A player that is no person, in the game this machine hosts. To the host it
// is a player like any other: it joins over a connection of this machine's
// own, brings one team, is ready whenever the switch takes a press and the
// rules are simultaneous turns, and plays each round on a match of its own
// that nobody sees (game::Match::play_unseen), with hands that do what comes
// to mind (BotHands). So no rule of the lobby or of a round knows of bots.
class Bot {
public:
    // Joins at once. `now_ms` is the app's clock, here and below.
    Bot(const BotOptions& options, std::shared_ptr<const BotFiles> files, std::uint64_t now_ms);

    Bot(const Bot&) = delete;
    Bot(Bot&&) = delete;
    Bot& operator=(const Bot&) = delete;
    Bot& operator=(Bot&&) = delete;
    // A round of its own being set up is waited for.
    ~Bot();

    // Once a frame; `ready_there` while the host has it ready. The host takes
    // a player's ready back without a word to the player, whose own row goes
    // on showing it.
    void follow(std::uint64_t now_ms, bool ready_there);

    [[nodiscard]] const std::string& nick() const { return nick_; }

    // Whether its team is in the game.
    [[nodiscard]] bool team_in() const;

    // Whether it is out of the game, and its connection ended: the host sent
    // it or its team away, or the game closed.
    [[nodiscard]] bool gone() const { return !setting_up_ && lobby_.gone(); }

private:
    using SetUp = std::expected<game::Match, std::string>;

    // Its part in the lobby and between the rounds.
    void wait_for_a_round(bool ready_there);
    void set_up(const wormnet::LobbyRound& round);
    // A frame of its `match`, and the round's end with the match's, however
    // that ended.
    void play(game::Match& match, std::uint64_t now_ms);

    std::string nick_;
    std::string team_;
    std::shared_ptr<const BotFiles> files_;
    BotChance chance_;
    BotHands hands_;
    controls::Devices devices_;
    // The connection outlives the match, whose session plays over it.
    wormnet::JoinedLobby lobby_;
    bool team_brought_ = false;
    OnlineMatch online_;
    std::optional<game::Match> match_;
    // The round's match while a thread sets it up. The connection is the
    // match's until then, so the lobby isn't followed.
    std::optional<utils::Background<SetUp>> setting_up_;
};

}  // namespace wh::app
