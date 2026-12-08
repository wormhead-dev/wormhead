// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <overlays/toast.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// A game in its lobby as the lobby page's shared controls ask it: the game
// the player hosts (HostGame) or the one it joined (JoinedGame). The app
// asks the one whose lobby shows; what only one side has, the host's START
// or a joined player's password, it asks that side.
class LobbyGame {
public:
    virtual ~LobbyGame() = default;

    // The teams in the lobby, in its order: none without a game.
    [[nodiscard]] virtual std::vector<wormnet::LobbyTeamRow> teams() const = 0;
    // The player's saved team `team`, at `place` in its team file, brought
    // into the lobby: the place it takes on the Teams panel, once in. None
    // when it can't go now.
    [[nodiscard]] virtual std::optional<std::size_t> bring_team(std::size_t place, const assets::Team& team,
                                                                rmlui::UI& ui) = 0;

    // What the lobby's Say says as it is typed in, and the line Enter sends
    // from it, which the lobby's chat box says.
    virtual void type_line(std::string_view line) = 0;
    virtual void say_line(std::string_view line, rmlui::UI& ui) = 0;
    // The player's ready switch pressed.
    virtual void press_ready(rmlui::UI& ui) = 0;

    // The round the game started, once the lobby hands it over, until it is
    // played.
    [[nodiscard]] virtual const wormnet::LobbyRound* round() const = 0;
    // Whether the lobby page shows the end screen or the match-over screen.
    [[nodiscard]] virtual bool between_rounds() const = 0;
    // The round is played, its match's session gone: the lobby goes on to
    // the end screen or the match-over screen, or after a round that didn't
    // end, the game ends. What a toast says of it, when the game says so
    // now.
    [[nodiscard]] virtual std::optional<Toast::Words> round_played(const game::OnlineRoundEnd& end, rmlui::UI& ui) = 0;
    // The round can't be played on this machine, `reason` says why: it is
    // given back as one that didn't end. What a toast says of it, when the
    // game says so now.
    [[nodiscard]] virtual std::optional<Toast::Words> round_refused(std::string&& reason, rmlui::UI& ui) = 0;

protected:
    // A game moves with the app, as each side does; it isn't copied or
    // moved as a LobbyGame alone.
    LobbyGame() = default;
    LobbyGame(const LobbyGame&) = default;
    LobbyGame(LobbyGame&&) = default;
    LobbyGame& operator=(const LobbyGame&) = default;
    LobbyGame& operator=(LobbyGame&&) = default;
};

}  // namespace wh::app
