// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/online_play.hh>

#include <rounds/round_codec.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/match_engine/tell_loading.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

// The longest recording under Settle, whatever the scheme's turn time.
constexpr std::uint32_t SETTLE_MOST_FRAMES = 1500;

// The waits of a round, in the session's ticks of 20 ms. A player's machine
// tells of its match every second. Once everybody still waited for has stood
// still for ten, one that runs but doesn't play, being minimised, sends what it
// has.
constexpr std::uint32_t PROGRESS_INTERVAL_TICKS = 50;
constexpr std::uint32_t STALL_TICKS = 500;
// The first round waits for machines that are still loading.
constexpr std::uint32_t FIRST_PROGRESS_TICKS = 3000;
// One that has stopped altogether has twenty more to come back and play on, so
// a stop of half a minute costs its player nothing, and the others no more
// than that. It has as long to answer once the turns are to be shown.
constexpr std::uint32_t CLOSING_GRACE_TICKS = 1000;
constexpr std::uint32_t REVEAL_TIMEOUT_TICKS = STALL_TICKS + CLOSING_GRACE_TICKS;
// A recording that keeps coming, a chunk now and then, has twice as long in
// all.
constexpr std::uint32_t REVEAL_LIMIT_TICKS = 2 * REVEAL_TIMEOUT_TICKS;
// The host may be silent for this long.
constexpr std::uint32_t HOST_SILENCE_TICKS = 3000;
// A host that has yet to be heard may still be loading, and has as long
// again.
constexpr std::uint32_t HOST_STARTUP_TICKS = HOST_SILENCE_TICKS + FIRST_PROGRESS_TICKS;
// What a round may take beyond its longest recording: the play-out before it
// ends at other times on other machines, and a slow one falls behind.
constexpr std::uint32_t COMMIT_SLACK_TICKS = 3000;

constexpr std::uint64_t MS_A_SECOND = 1000;
// The session's ticks a frame catches up at most, once the app fell behind:
// ours, as WA's network timer runs beside its frames and misses none.
constexpr std::uint64_t MOST_SERVICE_TICKS = 5;
constexpr int MOST_PRE_DEADLINE_POLLS = 16;
// Finite per-phase deferral cap so sustained control spam cannot stall reveal
// deadlines indefinitely.
constexpr int MOST_PHASE_DEFER_CALLS = 4;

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

// The longest recording of one of `match`'s rounds, in frames.
std::uint16_t round_frame_limit(const sim::MatchState& match) {
    constexpr auto HARD_MOST = static_cast<std::uint32_t>(protocol::session::ROUND_MAX_FRAMES);
    if (sim::immediate_turn_end(match)) {
        return static_cast<std::uint16_t>(std::min(sim::round_most_frames(match.settings), HARD_MOST));
    }

    const std::uint32_t turn =
        std::uint32_t{match.settings.turn_seconds} * static_cast<std::uint32_t>(sim::FRAMES_A_SECOND);
    return static_cast<std::uint16_t>(turn == 0 ? SETTLE_MOST_FRAMES : std::min(turn, SETTLE_MOST_FRAMES));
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

std::expected<match_setup::SetUpMatch, sim::setup::SetupStop> set_up_online(const match_setup::OnlineRequest& launch,
                                                                            const filesystem::GameFolder& folder,
                                                                            match_setup::SetupTrace& trace) {
    auto set_up =
        match_setup::set_up_match(launch.live.request, launch.live.land, folder, match_setup::GfxArchive::GFX, &trace);
    if (set_up) {
        set_menu(*set_up->built, launch.menu);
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
    , host_(session_ != nullptr && session_->host())
    , request_(std::move(request))
    , launched_(std::move(launched))
    , named_map_(std::move(named_map)) {}

void OnlinePlay::enable_rounds(const sim::MatchState& match, std::size_t action_count) {
    const sim::Settings& settings = match.settings;
    max_frames_ = round_frame_limit(match);
    protocol::session::RoundExchangeOptions options;
    options.max_frames = max_frames_;
    options.action_count = action_count;
    options.require_known_team_owner = true;
    options.commit_timeout_ticks = std::uint32_t{max_frames_} + COMMIT_SLACK_TICKS;
    options.reveal_timeout_ticks = REVEAL_TIMEOUT_TICKS;
    options.reveal_limit_ticks = REVEAL_LIMIT_TICKS;
    options.stall_ticks = STALL_TICKS;
    options.first_progress_ticks = FIRST_PROGRESS_TICKS;
    options.closing_grace_ticks = CLOSING_GRACE_TICKS;
    options.host_silence_ticks = HOST_SILENCE_TICKS;
    options.host_startup_ticks = HOST_STARTUP_TICKS;
    options.progress_interval_ticks = PROGRESS_INTERVAL_TICKS;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, options.team_owners.size());
    for (std::size_t index = 0; index < teams; ++index) {
        options.team_owners.at(index) = settings.roster.at(index).player;
    }

    round_number_ = 0;
    completed_taken_ = false;
    round_exchange_ = std::make_unique<protocol::session::RoundExchange>(*session_, options);
    round_exchange_->start_round(round_number_);
}

protocol::session::RoundPhase OnlinePlay::round_phase() const {
    return round_exchange_ ? round_exchange_->phase() : protocol::session::RoundPhase::IDLE;
}

bool OnlinePlay::round_submitted() const { return round_exchange_ && round_exchange_->local_submitted(); }

std::expected<std::size_t, std::string> OnlinePlay::submit_round(const RoundInput& input,
                                                                 const protocol::session::RoundNonce& nonce,
                                                                 std::uint32_t start_checksum) {
    if (!round_exchange_) {
        return std::unexpected("the match does not use simultaneous online rounds");
    }

    auto payload = encode_round_input(round_number_, input, max_frames_);
    if (!payload) {
        return std::unexpected(std::move(payload.error()));
    }

    // Minutes of a mouse in constant motion may outgrow the wire: the start of
    // them still counts.
    const auto fitting = round_exchange_->longest_payload(*payload);
    if (!fitting) {
        return std::unexpected(
            std::format("the round input can't be sent (error {})", std::to_underlying(fitting.error())));
    }

    const std::size_t sent = fitting->teams.empty() ? std::size_t{0} : std::size_t{fitting->teams.back().frame_count};
    if (sent < input.frames.size()) {
        spdlog::warn("the recording of round {} is too large: its first {} of {} frames are sent", round_number_, sent,
                     input.frames.size());
    }

    if (const auto submitted = round_exchange_->submit_local(nonce, *fitting, start_checksum); !submitted) {
        return std::unexpected(
            std::format("the round input could not be committed (error {})", std::to_underlying(submitted.error())));
    }

    return sent;
}

void OnlinePlay::note_progress() {
    if (round_exchange_) {
        round_exchange_->note_progress();
    }
}

bool OnlinePlay::drain_buffered_round(int& polls_left) {
    const auto initial_phase = round_exchange_->phase();
    while (polls_left > 0) {
        --polls_left;
        const bool had_inbound = session_->poll_round_now();
        round_exchange_->tick(0);
        if (!had_inbound || round_exchange_->phase() != initial_phase) {
            return true;
        }
    }

    return false;
}

bool OnlinePlay::has_pending_round_delivery() const { return round_exchange_ && round_exchange_->delivery_pending(); }

void OnlinePlay::begin_final_drain() {
    if (!round_exchange_ || !session_->host() || !round_exchange_->delivery_pending()) {
        return;
    }

    draining_final_ = true;
    final_drain_ticks_ = 0;
}

void OnlinePlay::advance_final_drain(std::uint32_t ticks) {
    if (!round_exchange_->delivery_pending()) {
        draining_final_ = false;
        return;
    }

    final_drain_ticks_ = std::numeric_limits<std::uint32_t>::max() - final_drain_ticks_ < ticks
                             ? std::numeric_limits<std::uint32_t>::max()
                             : final_drain_ticks_ + ticks;
    if (final_drain_ticks_ >= final_drain_limit_) {
        round_exchange_->drop_undelivered_peers();
        draining_final_ = false;
    }
}

std::optional<protocol::session::RoundResult> OnlinePlay::take_completed_round() {
    if (!round_exchange_ || completed_taken_ || round_exchange_->phase() != protocol::session::RoundPhase::COMPLETE) {
        return std::nullopt;
    }

    completed_taken_ = true;
    return round_exchange_->result();
}

void OnlinePlay::next_round() {
    if (!round_exchange_) {
        return;
    }

    ++round_number_;
    completed_taken_ = false;
    pending_reveal_drain_ = false;
    phase_defer_calls_ = 0;
    round_exchange_->start_round(round_number_);
}

void OnlinePlay::service(std::uint64_t now_ms) {
    const std::uint64_t due = now_ms * static_cast<std::uint64_t>(protocol::session::SERVICE_RATE) / MS_A_SECOND;
    std::uint64_t& next = next_tick_ ? *next_tick_ : next_tick_.emplace(due);
    const std::uint64_t elapsed_ticks = due >= next ? (due + 1 - next) : 0;
    // A frame that comes late catches up a few network service ticks, not all
    // it missed; round deadlines still advance by the true elapsed time.
    if (due + 1 > MOST_SERVICE_TICKS) {
        next = std::max(next, due + 1 - MOST_SERVICE_TICKS);
    }

    const protocol::session::RoundPhase phase_before = round_phase();
    const std::uint32_t round_before = round_number_;
    std::uint64_t service_ticks = 0;
    bool phase_changed = false;
    // Drain reveals before charging deadline ticks, including ordinary 20 ms
    // ticks with one tick remaining. If the budget runs out while input is
    // still arriving, defer charging ticks so buffered reveals finish draining
    // on the next service() call.
    int pre_deadline_polls_left = MOST_PRE_DEADLINE_POLLS;
    bool drain_complete = true;
    const auto try_reveal_drain = [&] {
        if (drain_buffered_round(pre_deadline_polls_left)) {
            pending_reveal_drain_ = false;
            drain_complete = true;
            phase_changed = round_exchange_->phase() != phase_before || round_exchange_->round() != round_before;
            if (phase_changed) {
                phase_defer_calls_ = 0;
            }

            return;
        }

        if (phase_defer_calls_ < MOST_PHASE_DEFER_CALLS) {
            ++phase_defer_calls_;
            pending_reveal_drain_ = true;
            drain_complete = false;
        } else {
            // Deferral budget exhausted under sustained control spam: stop
            // deferring so reveal deadlines always advance.
            pending_reveal_drain_ = false;
            drain_complete = true;
        }
    };
    if (round_exchange_ && pending_reveal_drain_) {
        if (round_exchange_->phase() != protocol::session::RoundPhase::REVEALING) {
            pending_reveal_drain_ = false;
            phase_defer_calls_ = 0;
        } else {
            try_reveal_drain();
        }
    }

    for (; next <= due; ++next) {
        session_->service();
        ++service_ticks;
        // Simultaneous matches run LiveSource instead of NetworkSource, so
        // drain Session::inbound here to let check_host_links() emit MASK.
        if (round_exchange_) {
            for (std::size_t peer = 0; peer < session_->peers(); ++peer) {
                while (!session_->inbound(peer).empty()) {
                    session_->pop_inbound(peer);
                }
            }

            // Advance round deadlines strictly on the 50 Hz service ticks; do
            // not charge pre-transition stall ticks to a newly entered phase.
            if (!drain_complete || phase_changed) {
                round_exchange_->tick(0);
            } else {
                if (round_exchange_->phase() == protocol::session::RoundPhase::REVEALING) {
                    try_reveal_drain();
                }

                phase_changed = round_exchange_->phase() != phase_before || round_exchange_->round() != round_before;
                if (!phase_changed) {
                    round_exchange_->tick(drain_complete ? 1 : 0);
                    phase_changed =
                        round_exchange_->phase() != phase_before || round_exchange_->round() != round_before;
                }

                if (phase_changed) {
                    phase_defer_calls_ = 0;
                }
            }

            if (draining_final_) {
                advance_final_drain(1);
            }
        }
    }

    if (round_exchange_ && elapsed_ticks > service_ticks) {
        if (!phase_changed && drain_complete && round_exchange_->phase() == protocol::session::RoundPhase::REVEALING) {
            try_reveal_drain();
        }

        const auto extra = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(elapsed_ticks - service_ticks, std::numeric_limits<std::uint32_t>::max()));
        if (!phase_changed && drain_complete) {
            round_exchange_->tick(extra);
            if (round_exchange_->phase() != phase_before || round_exchange_->round() != round_before) {
                phase_defer_calls_ = 0;
            }
        }

        if (draining_final_) {
            advance_final_drain(extra);
        }
    }
}

void OnlinePlay::tell_loading(std::int32_t percent, std::uint64_t now_ms) {
    if (finished()) {
        return;
    }

    match_engine::tell_loading(*session_, percent);
    service(now_ms);
}

OnlineRoundEnd OnlinePlay::finish(const std::optional<sim::RoundResults>& results, const filesystem::GameFolder& folder,
                                  std::uint32_t random) {
    if (round_exchange_ && session_->host()) {
        round_exchange_->flush_outbound();
        if (round_exchange_->delivery_pending()) {
            round_exchange_->drop_undelivered_peers();
        }
    }

    draining_final_ = false;
    round_exchange_.reset();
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
