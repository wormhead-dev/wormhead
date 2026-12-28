// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/session/round_exchange.hh>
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
// the Escape menu's bytes, which the start checksum doesn't cover.
[[nodiscard]] std::expected<match_setup::SetUpMatch, sim::setup::SetupStop> set_up_online(
    const match_setup::OnlineRequest& launch, const filesystem::GameFolder& folder, match_setup::SetupTrace& trace);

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

    // Default reveal and final-drain deadlines at 50 Hz (10 seconds).
    static constexpr std::uint32_t DEFAULT_REVEAL_TIMEOUT_TICKS = 500;
    static constexpr std::uint32_t DEFAULT_FINAL_DRAIN_TICKS = 500;

    // Enables WORMHEAD's Battle Royale commit-reveal exchange on this round's
    // session (only used for simultaneous matches). When `max_frames` is unset,
    // derives the limit from `settings.turn_seconds * FRAMES_A_SECOND`, capped
    // at ROUND_MAX_FRAMES. `placement` says the first round places a worm: it
    // gets the placement's own limit, and combat keeps this one.
    void enable_rounds(const sim::Settings& settings, std::size_t action_count,
                       std::optional<std::uint16_t> max_frames = std::nullopt, bool placement = false);

    [[nodiscard]] bool simultaneous() const { return round_exchange_ != nullptr; }

    [[nodiscard]] std::uint16_t max_round_frames() const { return max_frames_; }

    [[nodiscard]] protocol::session::RoundPhase round_phase() const;

    [[nodiscard]] std::uint32_t round_number() const { return round_number_; }

    [[nodiscard]] bool round_submitted() const;
    [[nodiscard]] std::expected<void, std::string> submit_round(const RoundInput& input,
                                                                const protocol::session::RoundNonce& nonce);
    [[nodiscard]] std::expected<void, std::string> close_round(std::uint64_t now_ms);
    [[nodiscard]] bool has_pending_round_delivery() const;
    void begin_final_drain();

    [[nodiscard]] bool final_drain_active() const { return draining_final_; }

    void set_final_drain_ticks(std::uint32_t ticks) { final_drain_limit_ = ticks; }

    [[nodiscard]] std::optional<protocol::session::RoundResult> take_completed_round();
    // `placement` as in enable_rounds, for the round that opens.
    void next_round(bool placement = false);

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
    // Destroyed before session_ so its reference stays valid.
    std::unique_ptr<protocol::session::RoundExchange> round_exchange_;
    std::uint16_t max_frames_ = static_cast<std::uint16_t>(protocol::session::ROUND_MAX_FRAMES);
    std::uint16_t combat_max_frames_ = max_frames_;
    std::uint32_t round_number_ = 0;
    bool completed_taken_ = false;
    bool draining_final_ = false;
    std::uint32_t final_drain_ticks_ = 0;
    std::uint32_t final_drain_limit_ = DEFAULT_FINAL_DRAIN_TICKS;
    sim::setup::MatchRequest request_;
    std::unique_ptr<const sim::setup::PreMatch> launched_;
    std::optional<std::string> named_map_;
    // The next of the session's ticks, from the app's time; none before the
    // first.
    std::optional<std::uint64_t> next_tick_;
    // Set when close_round() hit the per-call poll budget while input was
    // still arriving; service() completes the close once drained.
    std::optional<std::uint64_t> pending_close_ms_;
    // Set when a REVEALING pre-deadline drain hit its per-call poll budget;
    // the next service() resumes draining even before the next 20 ms tick.
    bool pending_reveal_drain_ = false;
    // Number of service()/close_round() calls deferred in the current phase.
    int phase_defer_calls_ = 0;

    [[nodiscard]] bool drain_buffered_round(int& polls_left);
    void advance_final_drain(std::uint32_t ticks);
};

}  // namespace wh::game
