// SPDX-License-Identifier: GPL-3.0-or-later
#include <bots/bot.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/teams/new_team.hh>
#include <wh/game/teams/random_names.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

using protocol::lobby::Step;

// A bot has no team file: its one team is the first of none.
constexpr std::size_t TEAM_PLACE = 0;
// A generator's low bits repeat soonest, so a draw takes the high ones.
constexpr std::uint32_t LOW_BITS = 16;

wormnet::JoinedLobbyOptions join_of(const BotOptions& options) {
    return {.address = network::address_text(network::LOOPBACK),
            .port = options.port,
            .join = {.nick = options.nick,
                     .game_id = options.game_id,
                     .password = options.password,
                     .flag = 1,
                     .version = {},
                     .seed = options.seed,
                     .plays_wormhead_rules = match_setup::plays_wormhead_rules}};
}

// The bot's team: a new one of the Team editor's, with worms named by it.
assets::Team made_team(std::string_view name, const BotFiles& files, math::Lcg& chance) {
    constexpr std::uint32_t GRAVES = 6;
    assets::Team team = game::new_team(filesystem::GameFolder(files.game_folder));
    team.name = assets::make_team_name(name);
    for (assets::TeamName& worm : team.worm_names) {
        worm = assets::make_team_name(game::random_name(chance.next() >> LOW_BITS));
    }

    team.grave = static_cast<std::int8_t>((chance.next() >> LOW_BITS) % GRAVES);
    return team;
}

}  // namespace

Bot::Bot(const BotOptions& options, std::shared_ptr<const BotFiles> files, std::uint64_t now_ms)
    : nick_(options.nick)
    , team_(options.team)
    , files_(std::move(files))
    , chance_(options.seed)
    , hands_(options.seed)
    , lobby_(join_of(options), files_->schemes, static_cast<std::int64_t>(now_ms)) {}

Bot::~Bot() = default;

void Bot::follow(std::uint64_t now_ms, bool ready_there) {
    if (setting_up_) {
        if (!setting_up_->done()) {
            return;
        }

        SetUp made = setting_up_->take();
        setting_up_.reset();
        if (made) {
            match_ = std::move(*made);
        } else {
            spdlog::warn("the bot {} can't play the round: {}", nick_, made.error());
            lobby_.round_played({}, static_cast<std::int64_t>(now_ms));
        }
    }

    lobby_.update(static_cast<std::int64_t>(now_ms));
    if (match_) {
        play(*match_, now_ms);
    } else if (const wormnet::LobbyRound* const round = lobby_.round(); round != nullptr) {
        set_up(*round);
    } else {
        wait_for_a_round(ready_there);
    }
}

bool Bot::team_in() const { return std::ranges::contains(lobby_.teams(), nick_, &wormnet::LobbyTeamRow::owner); }

void Bot::wait_for_a_round(bool ready_there) {
    if (lobby_.step() == Step::LOBBY) {
        if (!team_brought_) {
            team_brought_ = lobby_.bring_team(TEAM_PLACE, assets::loaded_team(made_team(team_, *files_, chance_)));
            if (team_brought_) {
                return;
            }
        }

        if (lobby_.team_on_its_way()) {
            return;
        }

        // No place was left for its team, or the host took it out: a bot is
        // there for its team alone.
        if (!team_in()) {
            spdlog::info("the bot {} leaves the game: its team isn't in", nick_);
            lobby_.leave();
            return;
        }
    }

    // The host waits for a bot's ready as for any player's, so none starts a
    // match bots can't play. A ready the host took back is on here still: a
    // press turns it off, and the next one on again.
    const bool ready = ready_there && lobby_.own_ready();
    if (!ready && lobby_.ready_takes() && match_setup::asks_simultaneous_turns(lobby_.wormhead_rules())) {
        lobby_.press_ready();
    }
}

void Bot::set_up(const wormnet::LobbyRound& round) {
    auto played =
        std::make_shared<const game::OnlineRound>(game::OnlineRound{.choices = round.choices,
                                                                    .links = round.links,
                                                                    .before = online_.start_round(round.next_round),
                                                                    .rounds_before = round.rounds_before});
    setting_up_.emplace([online = std::move(played), files = files_]() -> SetUp {
        SetUp match =
            game::Match::start_online(*online, files->game_folder, files->builtins, controls::default_bindings());
        if (match) {
            if (const auto unseen = match->play_unseen(); !unseen) {
                return std::unexpected(unseen.error());
            }
        }

        return match;
    });
}

void Bot::play(game::Match& match, std::uint64_t now_ms) {
    hands_.play(now_ms, match.recording_left_ms().has_value(), devices_);
    match.advance(now_ms, devices_);
    if (!match.end()) {
        return;
    }

    hands_.play(now_ms, false, devices_);
    game::OnlineRoundEnd end = match.finish_online(chance_.next()).value_or(game::OnlineRoundEnd{});
    match_.reset();
    // The next round goes on from this one. A bot keeps no statistics.
    static_cast<void>(online_.count(end.over, std::move(end.played)));
    lobby_.round_played(end.over, static_cast<std::int64_t>(now_ms));
}

}  // namespace wh::app
