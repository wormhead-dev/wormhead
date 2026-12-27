// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <online/game_schemes.hh>
#include <online/lobby_game.hh>
#include <online/password_window.hh>
#include <overlays/toast.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The game the player joined from the WormNET page, and its lobby as the
// player sees it (pages/lobby.rml). The join starts as JOIN GAME is pressed,
// and lives while the menu keeps the lobby: back leaves the game, as the
// menu going or the app stopping does. A join that ends otherwise says why
// on the lobby page, and once on a toast.
class JoinedGame final : public LobbyGame {
public:
    JoinedGame();

    // JOIN GAME on `game`: the player joins it by the WormNET nick made from
    // the `player`'s name, the join's numbers from `seed`, and the lobby page
    // shows it; the built-in schemes are `builtins`, the game's.
    // A game joined before is left. What a toast says of a game listed with
    // no address, which isn't joined.
    [[nodiscard]] std::optional<Toast::Words> join(const wormnet::ListedGame& game, std::string_view player,
                                                   const assets::BuiltinSchemes& builtins, std::uint32_t seed,
                                                   rmlui::UI& ui);
    // Once a frame, at `now_ms` on the app's clock; `kept` while the menu's
    // Game tab is on the lobby, or a round of the game plays. The lobby page
    // shows the lobby, but not while a round plays. What a toast says of a
    // join that ended, but by the player's leaving, the frame it ends.
    [[nodiscard]] std::optional<Toast::Words> follow(rmlui::UI& ui, bool kept, std::uint64_t now_ms);

    // The round the host started, once the player is in it, until it is
    // played (wormnet::JoinedLobby::round()).
    [[nodiscard]] const wormnet::LobbyRound* round() const override { return lobby_ ? lobby_->round() : nullptr; }

    // Whether the lobby page shows the end screen or the match-over screen.
    [[nodiscard]] bool between_rounds() const override;

    // The round is played, its match's session gone: the lobby goes on to
    // the end screen or the match-over screen as `end` says, or the join
    // ends after a round that didn't end (wormnet::JoinedLobby::round_played).
    // No toast: follow() tells of the join's end, the frame after.
    [[nodiscard]] std::optional<Toast::Words> round_played(const game::OnlineRoundEnd& end, rmlui::UI& ui) override;
    // The round can't be played on this machine, `reason` says why: it is
    // given back as one that didn't end, which ends the join. No toast: the
    // one follow() gives for the join's end says why.
    [[nodiscard]] std::optional<Toast::Words> round_refused(std::string&& reason, rmlui::UI& ui) override;

    // The player brings the team saved at `place` of its team file into the
    // game, as WA.exe's player does: the place it takes once the host takes
    // it, the first free one. None when it can't go now (not in the lobby, a
    // team on its way, the lobby full, a team of its name there), and for a
    // computer team, which WORMHEAD doesn't play (game::computer_team), as
    // the host's own lobby takes none.
    [[nodiscard]] std::optional<std::size_t> bring_team(std::size_t place, const assets::Team& team,
                                                        rmlui::UI& ui) override;
    // The player takes its team in slot `slot` back out of the game.
    void take_back_team(std::size_t slot, rmlui::UI& ui);
    // The teams in the game, in the lobby's order; none without a game.
    [[nodiscard]] std::vector<wormnet::LobbyTeamRow> teams() const override;

    // What Say says as the player types in it, and the line Enter sends
    // from it, as the host's: and /afk or /away, which make the player
    // ready whenever the host is, until it types in Say again. Say then
    // says so.
    void type_line(std::string_view line) override;
    void say_line(std::string_view line, rmlui::UI& ui) override;
    // The player's ready switch: a press turns it over, and once the host
    // started and waits for it, starts the game here too.
    void press_ready(rmlui::UI& ui) override;

    // Whether this player's own row is currently marked ready in the lobby.
    [[nodiscard]] bool own_ready() const { return lobby_ && lobby_->own_ready(); }

    // The scheme the host currently plays, as received by this client; none
    // until the player is in the lobby.
    [[nodiscard]] std::optional<protocol::lobby::HostedScheme> scheme() const {
        return lobby_ ? lobby_->scheme() : std::nullopt;
    }

    // Whether the host asks for the game's password, which the lobby's
    // password window takes, 30 s: the player types it in the window's box,
    // and JOIN gives it to the host, as WA.exe's join dialog's OK does. An
    // empty one isn't given: the window stays, and its 30 s stop.
    [[nodiscard]] bool password_asked() const { return lobby_ && lobby_->password_asked(); }

    void type_password(std::string_view password);
    void give_password(rmlui::UI& ui);
    // The lobby's password window: shown while the host asks, with the
    // milliseconds left while they count down.
    [[nodiscard]] PasswordWindow password_window() const;

    // Whether the lobby page shows a game joined: its join on its way, in,
    // or ended.
    [[nodiscard]] bool joined() const { return lobby_ != nullptr; }

    // Whether a game joined, or one left, still has its connection.
    [[nodiscard]] bool connected() const { return lobby_ != nullptr || !leaving_.empty(); }

private:
    void show(rmlui::UI& ui);
    void leave();
    // The milliseconds left to give the password asked, while they count
    // down.
    [[nodiscard]] std::optional<std::int64_t> password_left_ms() const;

    // Kept where they are as the app moves: a lobby holds them.
    std::unique_ptr<GameSchemes> schemes_;
    std::unique_ptr<wormnet::JoinedLobby> lobby_;
    // The game joined, as the WormNET page listed it, and the nick it was
    // joined by, in UTF-8.
    wormnet::ListedGame game_;
    std::string nick_;
    // Whether the join came into the lobby, whether the host asked for the
    // password, and whether the toast told why the join ended.
    bool in_ = false;
    bool asked_ = false;
    bool end_told_ = false;
    // Why the round couldn't be played here, which the toast tells of the
    // end in place of the lobby's own end.
    std::optional<std::string> refused_;
    // The app's milliseconds at the last frame.
    std::uint64_t now_ms_ = 0;
    // The name of the team brought, while the host hasn't taken it.
    std::string brought_;
    // What Say holds and the player didn't send, and what the password box
    // holds, in UTF-8.
    std::string line_;
    std::string password_;
    rmlui::PageValues shown_;
    // Games left, closing their connections.
    std::vector<std::unique_ptr<wormnet::JoinedLobby>> leaving_;
};

}  // namespace wh::app
