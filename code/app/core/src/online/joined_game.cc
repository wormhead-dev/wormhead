// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/joined_game.hh>

#include <online/join_end_text.hh>
#include <pages/lobby_page.hh>
#include <pages/match_setup_page.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

using protocol::lobby::Step;

// A game whose listed address was too long to keep has none (WA.exe:
// "Can't connect. Host Address too long.").
constexpr std::string_view ADDRESS_TOO_LONG = "Its host's address is too long.";
// What Say says once the player went away, as WA.exe's chat box does. The
// words are our own: WA's also say the player's turns are skipped, which
// nothing in a match does here.
constexpr std::string_view AWAY_NOTICE = "You're away: you are ready whenever the host is. Type here to come back.";

// The id a join of `game` names: its WormNET id as WA.exe writes it, or the
// local network's.
std::string game_id(const wormnet::ListedGame& game) {
    return game.local_network ? std::string(protocol::lan::GAME_ID) : std::format("{}", game.id);
}

}  // namespace

JoinedGame::JoinedGame() : schemes_(std::make_unique<GameSchemes>()) {}

std::optional<Toast::Words> JoinedGame::join(const wormnet::ListedGame& game, std::string_view player,
                                             const assets::BuiltinSchemes& builtins, std::uint32_t seed,
                                             rmlui::UI& ui) {
    if (game.address.empty()) {
        spdlog::info("couldn't join the game {}: {}", game.name, ADDRESS_TOO_LONG);
        return Toast::Words{.heading = "You couldn't join", .name = game.name, .reason = std::string(ADDRESS_TOO_LONG)};
    }

    if (lobby_) {
        leave();
    }

    game_ = game;
    schemes_->use(builtins);
    nick_ = protocol::wormnet::irc::nick_from(player);
    in_ = false;
    asked_ = false;
    end_told_ = false;
    refused_.reset();
    brought_.clear();
    line_.clear();
    password_.clear();
    shown_.clear();
    spdlog::info("joining the game {} of {} at {}:{} as {}", game_.name, game_.host, game_.address, game_.port, nick_);
    lobby_ = std::make_unique<wormnet::JoinedLobby>(
        wormnet::JoinedLobbyOptions{.address = game_.address,
                                    .port = game_.port,
                                    .join = {.nick = nick_,
                                             .game_id = game_id(game_),
                                             .password = std::nullopt,
                                             .flag = 1,
                                             .version = {},
                                             .seed = seed,
                                             .plays_wormhead_rules =
                                                 [](std::span<const std::uint8_t> rules) {
                                                     // MatchScreen does not yet drive simultaneous
                                                     // recording and round exchange, so reject them
                                                     // at lobby admission for now.
                                                     const auto parsed = match_setup::wormhead_rules_for_match(rules);
                                                     return parsed.has_value() &&
                                                            (!*parsed || (*parsed)->turn_mode !=
                                                                             sim::WormheadTurnMode::SIMULTANEOUS);
                                                 }}},
        *schemes_, static_cast<std::int64_t>(now_ms_));
    show(ui);
    return std::nullopt;
}

std::optional<Toast::Words> JoinedGame::follow(rmlui::UI& ui, bool kept, std::uint64_t now_ms) {
    now_ms_ = now_ms;
    const auto now = static_cast<std::int64_t>(now_ms);
    if (lobby_ && !kept) {
        leave();
    }

    for (const std::unique_ptr<wormnet::JoinedLobby>& leaving : leaving_) {
        leaving->update(now);
    }
    std::erase_if(leaving_, [](const std::unique_ptr<wormnet::JoinedLobby>& leaving) { return leaving->gone(); });

    if (!lobby_) {
        return std::nullopt;
    }

    lobby_->update(now);
    // While a round plays, the lobby takes nothing from the host, and its
    // page is set aside: round_played() shows it again.
    if (round() == nullptr) {
        show(ui);
    }

    if (lobby_->password_asked() && !std::exchange(asked_, true)) {
        spdlog::info("the game {} asks for its password", game_.name);
    }

    if (lobby_->step() == Step::LOBBY && !std::exchange(in_, true)) {
        spdlog::info("in the game {} of {}", game_.name, game_.host);
    }

    if (!brought_.empty() && !lobby_->team_on_its_way()) {
        if (lobby_->team_refused()) {
            spdlog::info("the game {} didn't take the team {}", game_.name, brought_);
        }
        brought_.clear();
    }

    // A start the player is in is no end: the round plays.
    if (lobby_->step() != Step::ENDED || lobby_->end() == protocol::lobby::End::STARTED ||
        std::exchange(end_told_, true)) {
        return std::nullopt;
    }

    const std::string reason = refused_.value_or(join_end_text(lobby_->end()));
    spdlog::info("{} the game {}: {}", in_ ? "out of" : "couldn't join", game_.name, reason);
    return Toast::Words{
        .heading = in_ ? "You're out of the game" : "You couldn't join", .name = game_.name, .reason = reason};
}

std::optional<Toast::Words> JoinedGame::round_played(const game::OnlineRoundEnd& end, rmlui::UI& ui) {
    if (round() == nullptr) {
        return std::nullopt;
    }

    lobby_->round_played(end.over, static_cast<std::int64_t>(now_ms_));
    spdlog::info("a round of the game {} {}", game_.name,
                 end.over.end == protocol::lobby::RoundEnd::UNFINISHED ? "didn't end" : "is played");
    show(ui);
    return std::nullopt;
}

std::optional<Toast::Words> JoinedGame::round_refused(std::string&& reason, rmlui::UI& ui) {
    if (round() == nullptr) {
        return std::nullopt;
    }

    refused_ = std::move(reason);
    return round_played({}, ui);
}

std::optional<std::size_t> JoinedGame::bring_team(std::size_t place, const assets::Team& team, rmlui::UI& ui) {
    // The first free place: the host puts the team after those in.
    const std::size_t free_place = teams().size();
    if (game::computer_team(team)) {
        spdlog::debug("the game {} takes no computer team from place {} of the team file", game_.name, place);
        return std::nullopt;
    }

    if (!lobby_ || !lobby_->bring_team(place, assets::loaded_team(team))) {
        spdlog::debug("the game {} takes no team from place {} of the team file now", game_.name, place);
        return std::nullopt;
    }

    brought_ = team_name(team);
    spdlog::info("the team {} goes to the game {}", brought_, game_.name);
    show(ui);
    return free_place;
}

void JoinedGame::take_back_team(std::size_t slot, rmlui::UI& ui) {
    const std::vector<wormnet::LobbyTeamRow> in = teams();
    const auto team = std::ranges::find(in, slot, &wormnet::LobbyTeamRow::slot);
    if (team == in.end() || !lobby_->take_back_team(slot)) {
        return;
    }

    spdlog::info("the team {} leaves the game {}", team->name, game_.name);
    show(ui);
}

std::vector<wormnet::LobbyTeamRow> JoinedGame::teams() const {
    return lobby_ ? lobby_->teams() : std::vector<wormnet::LobbyTeamRow>();
}

void JoinedGame::type_line(std::string_view line) {
    // The page sets Say's text too: only the player's own changes end away.
    if (line == line_) {
        return;
    }

    line_ = line;
    if (lobby_ && lobby_->away()) {
        lobby_->come_back();
        spdlog::info("back in the game {}", game_.name);
    }
}

void JoinedGame::say_line(std::string_view line, rmlui::UI& ui) {
    line_.clear();
    if (!lobby_) {
        return;
    }

    if (lobby_->say(line)) {
        spdlog::info("away in the game {}", game_.name);
        line_ = AWAY_NOTICE;
    }

    show(ui);
}

void JoinedGame::press_ready(rmlui::UI& ui) {
    if (lobby_ && lobby_->press_ready()) {
        show(ui);
    }
}

void JoinedGame::type_password(std::string_view password) { password_ = password; }

void JoinedGame::give_password(rmlui::UI& ui) {
    if (!password_asked()) {
        return;
    }

    lobby_->give_password(std::exchange(password_, {}));
    if (!lobby_->password_asked()) {
        spdlog::info("the password goes to the game {}", game_.name);
    }

    show(ui);
}

void JoinedGame::show(rmlui::UI& ui) {
    const std::vector<wormnet::LobbyPlayer> players = lobby_->players();
    const std::vector<wormnet::LobbyTeamRow> teams = lobby_->teams();
    const std::vector<wormnet::LobbyChatLine> chat = lobby_->chat();
    const std::string map = lobby_->map_name();
    const Step step = lobby_->step();
    std::optional<LobbyRounds> rounds;
    if (between_rounds()) {
        rounds = LobbyRounds{.match_over = step == Step::MATCH_OVER,
                             .played = lobby_->played_rounds(),
                             .can_go_back = false,
                             .too_old = {},
                             .ready_takes = false,
                             .can_start = false};
    }

    show_lobby(ui,
               {.name = game_.name,
                .room = game_.channel.empty() ? std::nullopt : std::optional<std::string_view>(game_.channel),
                .host = game_.host,
                .players = players,
                .teams = teams,
                .can_add = lobby_->step() == Step::LOBBY && teams.size() < protocol::lobby::TEAM_SLOTS,
                .chat = chat,
                .scheme = lobby_->scheme(),
                .map = map,
                .side = LobbyJoin{.step = lobby_->step(),
                                  .end = lobby_->end(),
                                  .nick = nick_,
                                  .typed = line_,
                                  .ready_takes = lobby_->ready_takes(),
                                  .start_pending = lobby_->start_pending(),
                                  .password_asked = lobby_->password_asked(),
                                  .password = password_,
                                  .password_left_ms = password_left_ms(),
                                  .password_sent = lobby_->password_sent(),
                                  .country = game_.country},
                .rounds = rounds},
               shown_);
}

bool JoinedGame::between_rounds() const {
    const Step step = lobby_ ? lobby_->step() : Step::ENDED;
    return step == Step::END_SCREEN || step == Step::MATCH_OVER;
}

PasswordWindow JoinedGame::password_window() const {
    return {.shown = password_asked(), .left_ms = lobby_ ? password_left_ms() : std::nullopt};
}

std::optional<std::int64_t> JoinedGame::password_left_ms() const {
    const std::optional<std::int64_t> deadline = lobby_->password_deadline();
    if (!deadline) {
        return std::nullopt;
    }

    return std::max<std::int64_t>(*deadline - static_cast<std::int64_t>(now_ms_), 0);
}

void JoinedGame::leave() {
    // A join that ended has nothing to say as it goes.
    if (lobby_->step() != Step::ENDED) {
        spdlog::info("leaving the game {}", game_.name);
        lobby_->leave();
    }

    leaving_.push_back(std::move(lobby_));
}

}  // namespace wh::app
