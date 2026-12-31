// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <rounds/round_input.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings.hh>

#include <cstddef>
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

// An online round as the match plays it: the session its commands go through
// when it has a network (MatchPlay::network), and what its end is counted
// from.
class OnlinePlay {
public:
    // `request` as the round set up from it, `launched` its pre-match as the
    // land left it; `named_map` a library map's name.
    OnlinePlay(std::unique_ptr<protocol::session::Session> session, sim::setup::MatchRequest request,
               std::unique_ptr<const sim::setup::PreMatch> launched, std::optional<std::string> named_map);

    // Only until the round is finished (finished()).
    [[nodiscard]] protocol::session::Session& session() { return *session_; }

    // Whether this machine hosts the match, which stays so once it is finished.
    [[nodiscard]] bool host() const { return host_; }

    // The default final-drain deadline at 50 Hz (10 seconds).
    static constexpr std::uint32_t DEFAULT_FINAL_DRAIN_TICKS = 500;

    // Enables WORMHEAD's Battle Royale commit-reveal exchange on the session of
    // `match`, a simultaneous match as it was set up.
    void enable_rounds(const sim::MatchState& match, std::size_t action_count);

    [[nodiscard]] bool simultaneous() const { return round_exchange_ != nullptr; }

    [[nodiscard]] std::uint16_t max_round_frames() const { return max_frames_; }

    [[nodiscard]] protocol::session::RoundPhase round_phase() const;

    [[nodiscard]] std::uint32_t round_number() const { return round_number_; }

    [[nodiscard]] bool round_submitted() const;
    // Commits this machine's recording of the round, taken from a match of
    // `start_checksum`, and tells how many of its frames: of one too large for
    // the wire, as many from its start as fit.
    [[nodiscard]] std::expected<std::size_t, std::string> submit_round(const RoundInput& input,
                                                                       const protocol::session::RoundNonce& nonce,
                                                                       std::uint32_t start_checksum);
    // This machine's match has moved, which the others wait for.
    void note_progress();

    // The host closes the round: a recording under way is committed as it is.
    [[nodiscard]] bool closing() const { return round_exchange_ && round_exchange_->closing(); }

    [[nodiscard]] bool has_pending_round_delivery() const;
    void begin_final_drain();

    [[nodiscard]] bool final_drain_active() const { return draining_final_; }

    void set_final_drain_ticks(std::uint32_t ticks) { final_drain_limit_ = ticks; }

    [[nodiscard]] std::optional<protocol::session::RoundResult> take_completed_round();
    void next_round();

    // The session's ticks due by `now_ms`, 50 a second, at most five behind.
    void service(std::uint64_t now_ms);

    // A percent the round's loading screen published, sent to the peers at
    // once, then the session's ticks due by `now_ms`, as WA.exe services the
    // session after it. Nothing once the round is finished.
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
    bool host_ = false;
    // Destroyed before session_ so its reference stays valid.
    std::unique_ptr<protocol::session::RoundExchange> round_exchange_;
    std::uint16_t max_frames_ = static_cast<std::uint16_t>(protocol::session::ROUND_MAX_FRAMES);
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
    // Set when a REVEALING pre-deadline drain hit its per-call poll budget;
    // the next service() resumes draining even before the next 20 ms tick.
    bool pending_reveal_drain_ = false;
    // Number of service() calls deferred in the current phase.
    int phase_defer_calls_ = 0;

    [[nodiscard]] bool drain_buffered_round(int& polls_left);
    void advance_final_drain(std::uint32_t ticks);
};

}  // namespace wh::game
