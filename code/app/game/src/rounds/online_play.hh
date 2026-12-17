// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/settings.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::game {

// The round's request, land and Escape menu, as WA's lobby launches it: the
// first round of the match from the lobby's tables (online_request); a later
// one goes on from the round before, over the players and teams the lobby has
// left, on the map as the lobby holds it, with the start message's seed and
// logic version, on a joined machine and on the host alike. A built-in scheme
// comes from `builtins`, the game's.
[[nodiscard]] std::expected<match_setup::OnlineRequest, sim::setup::SetupStop> online_launch(
    const OnlineRound& round, const assets::BuiltinSchemes& builtins);

// The round set up on the game's files as the lobby's start leaves it: the
// match as recording starts, then what the lobby sets before the match runs,
// the Escape menu's bytes, which the start checksum doesn't cover, and the
// game's WORMHEAD rules block, which the match turns on after its setup.
[[nodiscard]] std::expected<match_setup::SetUpMatch, sim::setup::SetupStop> set_up_online(
    const match_setup::OnlineRequest& launch, std::span<const std::uint8_t> wormhead_rules,
    const filesystem::GameFolder& folder, match_setup::SetupTrace& trace);

// The round's session on the round's `links`, for this machine's player
// among the round's participants as the settings count them.
[[nodiscard]] std::expected<std::unique_ptr<protocol::session::Session>, std::string> round_session(
    const sim::Settings& settings, std::vector<protocol::session::Link*> links);

// An online round as the match plays it: the session its commands go
// through, and what its end is counted from.
class OnlinePlay {
public:
    // `request` as the round set up from it, `launched` its pre-match as the
    // land left it; `named_map` a library map's name.
    OnlinePlay(std::unique_ptr<protocol::session::Session> session, sim::setup::MatchRequest request,
               std::unique_ptr<const sim::setup::PreMatch> launched, std::optional<std::string> named_map);

    [[nodiscard]] protocol::session::Session& session() { return *session_; }

    // The session's ticks due by `now_ms`, 50 a second, at most five behind.
    void service(std::uint64_t now_ms);

    // A percent the round's loading screen published, sent to the peers at
    // once, then the session's ticks due by `now_ms`, as WA.exe services the
    // session after it.
    void tell_loading(std::int32_t percent, std::uint64_t now_ms);

    // The session goes, which puts the links back on the lobby's channel,
    // and how the round ended: UNFINISHED without `results`, a round that
    // didn't end or doesn't count. The host's next round on a library map
    // picks its seed from `random`, the machine's random bits.
    [[nodiscard]] OnlineRoundEnd finish(const std::optional<sim::RoundResults>& results,
                                        const filesystem::GameFolder& folder, std::uint32_t random);

    [[nodiscard]] bool finished() const { return session_ == nullptr; }

private:
    std::unique_ptr<protocol::session::Session> session_;
    sim::setup::MatchRequest request_;
    std::unique_ptr<const sim::setup::PreMatch> launched_;
    std::optional<std::string> named_map_;
    // The next of the session's ticks, from the app's time; none before the
    // first.
    std::optional<std::uint64_t> next_tick_;
};

}  // namespace wh::game
