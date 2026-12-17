// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/online_play.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/match_engine/tell_loading.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/state/match_state.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

constexpr std::uint64_t MS_A_SECOND = 1000;
// The session's ticks a frame catches up at most, once the app fell behind:
// ours, as WA's network timer runs beside its frames and misses none.
constexpr std::uint64_t MOST_SERVICE_TICKS = 5;

// After a match (the first round or another): a round that did not end leaves
// the game; the round's standings give the winner the screens report, the
// roster record's alliance byte, and the lobby counts its win.
protocol::lobby::RoundOver round_over(const sim::setup::MatchRequest& played, const sim::setup::PreMatch& launched,
                                      const sim::RoundResults& results, const sim::setup::CountedRound& counted) {
    protocol::lobby::RoundOver over;
    if (counted.outcome == sim::setup::RoundOutcome::QUIT) {
        return over;
    }

    over.end = counted.outcome == sim::setup::RoundOutcome::NEXT_ROUND ? protocol::lobby::RoundEnd::NEXT_ROUND
                                                                       : protocol::lobby::RoundEnd::MATCH_OVER;
    const auto& roster = launched.settings.roster;
    if (const std::optional<std::size_t> winner = sim::setup::round_winner(results);
        winner && *winner < roster.size()) {
        // The team selector's alliance byte: the team's colour, which the lobby
        // matches with its teams' (team::COLOUR).
        over.winner_alliance = roster.at(*winner).speech_bank;
    }

    for (std::size_t slot = 0; slot < played.teams.size(); ++slot) {
        const auto& before = played.teams.at(slot);
        const auto& after = counted.request.teams.at(slot);
        if (before && after && before->wins != after->wins) {
            over.counted = true;
        }
    }

    return over;
}

void set_menu(sim::setup::BuiltMatch& built, const match_setup::OnlineMenu& menu) {
    built.settings.menu_without_draw = menu.without_draw ? 1 : 0;
    built.settings.menu_without_sudden_death = menu.without_sudden_death ? 1 : 0;
    built.settings.menu_without_wins = menu.without_wins ? 1 : 0;
    built.state.settings.menu_without_draw = menu.without_draw;
    built.state.settings.menu_without_sudden_death = menu.without_sudden_death;
}

}  // namespace

std::expected<match_setup::OnlineRequest, sim::setup::SetupStop> online_launch(const OnlineRound& round,
                                                                               const assets::BuiltinSchemes& builtins) {
    if (!round.before) {
        return match_setup::online_request(round.choices, builtins);
    }

    const PlayedRound& before = *round.before;
    return match_setup::next_online_request(round.choices, builtins, before.counted, before.launched, before.results);
}

std::expected<match_setup::SetUpMatch, sim::setup::SetupStop> set_up_online(
    const match_setup::OnlineRequest& launch, std::span<const std::uint8_t> wormhead_rules,
    const filesystem::GameFolder& folder, match_setup::SetupTrace& trace) {
    auto set_up =
        match_setup::set_up_match(launch.live.request, launch.live.land, folder, match_setup::GfxArchive::GFX, &trace);
    if (!set_up) {
        return set_up;
    }

    set_menu(*set_up->built, launch.menu);
    if (!wormhead_rules.empty()) {
        const auto rules = match_setup::read_wormhead_rules(wormhead_rules);
        if (!rules) {
            return std::unexpected(sim::setup::SetupStop{.blocker = sim::setup::SetupBlocker::RULES_UNREADABLE,
                                                         .detail = "a game's WORMHEAD rules do not read"});
        }

        match_setup::apply_wormhead_rules(*set_up, *rules);
    }

    return set_up;
}

std::expected<std::unique_ptr<protocol::session::Session>, std::string> round_session(
    const sim::Settings& settings, std::vector<protocol::session::Link*> links) {
    if (settings.local_player < 0) {
        return std::unexpected("this machine has no player in the round");
    }

    const std::size_t peers = std::min<std::size_t>(settings.participant_count, settings.participant_versions.size());
    protocol::session::SessionOptions options{.peers = peers,
                                              .local = static_cast<std::size_t>(settings.local_player),
                                              .logic_version = settings.logic_version,
                                              .peer_versions = {},
                                              .frame_capacity = protocol::session::FRAME_CAPACITY};
    options.peer_versions.assign(settings.participant_versions.begin(),
                                 std::next(settings.participant_versions.begin(), static_cast<std::ptrdiff_t>(peers)));
    auto setup = protocol::session::Setup::make(std::move(options), std::move(links));
    if (!setup) {
        return std::unexpected(
            std::format("the round's session doesn't set up (error {})", std::to_underlying(setup.error())));
    }

    return std::make_unique<protocol::session::Session>(std::move(setup).value());
}

OnlinePlay::OnlinePlay(std::unique_ptr<protocol::session::Session> session, sim::setup::MatchRequest request,
                       std::unique_ptr<const sim::setup::PreMatch> launched, std::optional<std::string> named_map)
    : session_(std::move(session))
    , request_(std::move(request))
    , launched_(std::move(launched))
    , named_map_(std::move(named_map)) {}

void OnlinePlay::service(std::uint64_t now_ms) {
    const std::uint64_t due = now_ms * static_cast<std::uint64_t>(protocol::session::SERVICE_RATE) / MS_A_SECOND;
    std::uint64_t& next = next_tick_ ? *next_tick_ : next_tick_.emplace(due);
    // A frame that comes late catches up a few ticks, not all it missed.
    if (due + 1 > MOST_SERVICE_TICKS) {
        next = std::max(next, due + 1 - MOST_SERVICE_TICKS);
    }

    for (; next <= due; ++next) {
        session_->service();
    }
}

void OnlinePlay::tell_loading(std::int32_t percent, std::uint64_t now_ms) {
    match_engine::tell_loading(*session_, percent);
    service(now_ms);
}

OnlineRoundEnd OnlinePlay::finish(const std::optional<sim::RoundResults>& results, const filesystem::GameFolder& folder,
                                  std::uint32_t random) {
    session_.reset();
    // After the match the host's screen picks a library map's next seed; for
    // any other map the rolling seed is what the round's setup rolled it on to.
    OnlineRoundEnd ended{
        .over = {},
        .rolling_seed = named_map_ ? match_setup::named_map_seed(folder, *named_map_, random) : launched_->rolling_seed,
        .played = std::nullopt};
    if (!results) {
        return ended;
    }

    auto counted = sim::setup::count_round(request_, *launched_, *results);
    if (!counted) {
        spdlog::warn("the round isn't counted: {}", counted.error().detail);
        return ended;
    }

    ended.over = round_over(request_, *launched_, *results, *counted);
    if (counted->outcome != sim::setup::RoundOutcome::QUIT) {
        ended.played = PlayedRound{.counted = std::move(counted->request), .launched = *launched_, .results = *results};
    }

    return ended;
}

}  // namespace wh::game
