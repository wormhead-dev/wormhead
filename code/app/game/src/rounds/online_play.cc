// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/online_play.hh>

#include <rounds/round_codec.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/match_engine/tell_loading.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match/placement.hh>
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
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

// The longest recording of a worm's placement, which has its own clock
// whatever the scheme's turn time.
constexpr auto PLACEMENT_FRAMES = static_cast<std::uint16_t>(sim::MANUAL_PLACEMENT_TIME_MS / sim::FRAME_MS);

constexpr std::uint64_t MS_A_SECOND = 1000;
// The session's ticks a frame catches up at most, once the app fell behind:
// ours, as WA's network timer runs beside its frames and misses none.
constexpr std::uint64_t MOST_SERVICE_TICKS = 5;
constexpr int MOST_PRE_DEADLINE_POLLS = 16;
// Finite per-phase deferral cap so sustained control spam cannot stall
// close_round() or reveal deadlines indefinitely.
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

std::uint16_t round_frame_limit(const sim::Settings& settings, std::optional<std::uint16_t> override_limit) {
    constexpr auto HARD_MAX = static_cast<std::uint16_t>(protocol::session::ROUND_MAX_FRAMES);
    if (override_limit) {
        return std::min(*override_limit, HARD_MAX);
    }

    if (settings.turn_seconds == 0) {
        return HARD_MAX;
    }

    const std::size_t scaled = std::size_t{settings.turn_seconds} * static_cast<std::size_t>(sim::FRAMES_A_SECOND);
    return static_cast<std::uint16_t>(std::min<std::size_t>(scaled, HARD_MAX));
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
    , request_(std::move(request))
    , launched_(std::move(launched))
    , named_map_(std::move(named_map)) {}

void OnlinePlay::enable_rounds(const sim::Settings& settings, std::size_t action_count,
                               std::optional<std::uint16_t> max_frames, bool placement) {
    combat_max_frames_ = round_frame_limit(settings, max_frames);
    max_frames_ = placement ? PLACEMENT_FRAMES : combat_max_frames_;
    protocol::session::RoundExchangeOptions options;
    options.max_frames = max_frames_;
    options.action_count = action_count;
    options.require_known_team_owner = true;
    options.reveal_timeout_ticks = DEFAULT_REVEAL_TIMEOUT_TICKS;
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

std::expected<void, std::string> OnlinePlay::submit_round(const RoundInput& input,
                                                          const protocol::session::RoundNonce& nonce) {
    if (!round_exchange_) {
        return std::unexpected("the match does not use simultaneous online rounds");
    }

    auto payload = encode_round_input(round_number_, input, max_frames_);
    if (!payload) {
        return std::unexpected(std::move(payload.error()));
    }

    if (const auto submitted = round_exchange_->submit_local(nonce, *payload); !submitted) {
        return std::unexpected(
            std::format("the round input could not be committed (error {})", std::to_underlying(submitted.error())));
    }

    return {};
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

std::expected<void, std::string> OnlinePlay::close_round(std::uint64_t now_ms) {
    if (!round_exchange_ || !session_->host() ||
        round_exchange_->phase() != protocol::session::RoundPhase::COMMITTING) {
        return std::unexpected("only the host can close an active committing round");
    }

    const std::uint64_t due = now_ms * static_cast<std::uint64_t>(protocol::session::SERVICE_RATE) / MS_A_SECOND;
    int polls_left = MOST_PRE_DEADLINE_POLLS;
    const bool drained = drain_buffered_round(polls_left);
    if (round_exchange_->phase() == protocol::session::RoundPhase::REVEALING) {
        pending_close_ms_.reset();
        phase_defer_calls_ = 0;
        next_tick_ = next_tick_ ? std::max(*next_tick_, due) : due;
        return {};
    }

    if (!drained && phase_defer_calls_ < MOST_PHASE_DEFER_CALLS) {
        ++phase_defer_calls_;
        pending_close_ms_ = pending_close_ms_ ? std::min(*pending_close_ms_, now_ms) : now_ms;
        return {};
    }

    pending_close_ms_.reset();
    phase_defer_calls_ = 0;
    if (round_exchange_->phase() == protocol::session::RoundPhase::COMMITTING && !round_exchange_->close_round()) {
        return std::unexpected("only the host can close an active committing round");
    }

    if (round_exchange_->phase() == protocol::session::RoundPhase::REVEALING) {
        next_tick_ = next_tick_ ? std::max(*next_tick_, due) : due;
    }

    return {};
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

void OnlinePlay::next_round(bool placement) {
    if (!round_exchange_) {
        return;
    }

    ++round_number_;
    completed_taken_ = false;
    pending_close_ms_.reset();
    pending_reveal_drain_ = false;
    phase_defer_calls_ = 0;
    max_frames_ = placement ? PLACEMENT_FRAMES : combat_max_frames_;
    round_exchange_->start_round(round_number_, max_frames_);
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
    // Drain reveals and deferred closes before charging deadline ticks,
    // including ordinary 20 ms ticks with one tick remaining. If the budget
    // runs out while input is still arriving, defer charging ticks so
    // buffered commits/reveals finish draining on the next service() call.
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
    if (round_exchange_ && pending_close_ms_) {
        const std::uint64_t close_ms = *pending_close_ms_;
        const bool drained = round_exchange_->phase() == protocol::session::RoundPhase::COMMITTING
                                 ? drain_buffered_round(pre_deadline_polls_left)
                                 : true;
        if (!drained && phase_defer_calls_ < MOST_PHASE_DEFER_CALLS) {
            ++phase_defer_calls_;
            drain_complete = false;
        } else {
            pending_close_ms_.reset();
            phase_defer_calls_ = 0;
            if (round_exchange_->phase() == protocol::session::RoundPhase::COMMITTING) {
                static_cast<void>(round_exchange_->close_round());
            }

            if (round_exchange_->phase() == protocol::session::RoundPhase::REVEALING) {
                const std::uint64_t close_due =
                    close_ms * static_cast<std::uint64_t>(protocol::session::SERVICE_RATE) / MS_A_SECOND;
                next = std::max(next, close_due);
            }

            phase_changed = round_exchange_->phase() != phase_before || round_exchange_->round() != round_before;
        }
    }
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
