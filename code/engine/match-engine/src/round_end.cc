// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/round_end.hh>

#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/state/manager.hh>

#include <variant>

namespace wh::match_engine {

namespace {

constexpr std::int32_t WHOLE_FADE = 0x10000;
constexpr std::int32_t FADE_STEP = 1310;

// Whether the manager has seen the round over.
bool round_over(const sim::MatchState& match) {
    const auto* root = match.objects.find(match.objects.root());
    if (root == nullptr) {
        return false;
    }

    const auto* manager = std::get_if<sim::Manager>(&root->kind);
    return manager != nullptr && manager->turn.round_over != 0;
}

}  // namespace

// Phase 4 from no fade; a stopped engine stays stopped.
void RoundEnd::begin() {
    if (phase_ != EnginePhase::STOPPED) {
        phase_ = EnginePhase::FADING;
    }

    fade_ = 0;
}

void RoundEnd::heard(std::span<const sim::Command> commands) {
    for (const sim::Command& command : commands) {
        if (command.id != sim::MessageId::MATCH_END) {
            continue;
        }

        // A word the command does not carry reads as 0 (WA.exe reads what its
        // command buffer last held).
        const auto end =
            sim::decode<sim::MatchEnd>({.id = command.id, .payload = command.payload, .size = command.size});
        // Kinds 0 to 2 end the round whatever the second word.
        const sim::EndState kind = end.kind;
        const bool ends = kind == sim::EndState::PLAYING || kind == sim::EndState::QUIT || kind == sim::EndState::DRAW;
        if (end.answer != 0 && !ends) {
            continue;
        }

        if (state_ != sim::EndState::PLAYING || ending()) {
            continue;
        }

        begin();
        state_ = kind;
    }
}

bool RoundEnd::check_round_over(const sim::MatchState& match) {
    // Not once the engine has stopped: WA.exe runs no more frames.
    if (stopped() || state_ != sim::EndState::PLAYING || !round_over(match)) {
        return false;
    }

    state_ = sim::EndState::ROUND_OVER;
    begin();
    return true;
}

// The engine runs no frame once it has stopped (Engine::network_frame).
bool RoundEnd::check_round_over_online(const sim::MatchState& match) {
    if (state_ != sim::EndState::PLAYING || !round_over(match)) {
        return false;
    }

    state_ = sim::EndState::ROUND_OVER;
    phase_ = EnginePhase::WAITING;
    return true;
}

void RoundEnd::end_wait() { begin(); }

bool RoundEnd::fade_frame() {
    if (phase_ == EnginePhase::STOPPED) {
        return false;
    }

    if (phase_ != EnginePhase::FADING) {
        return true;
    }

    // The fade's whole part, which only grows from 0.
    if (fade_ >= WHOLE_FADE) {
        phase_ = EnginePhase::STOPPED;
        return false;
    }

    fade_ += FADE_STEP;
    return true;
}

void RoundEnd::quit() {
    state_ = sim::EndState::QUIT;
    begin();
}

void RoundEnd::draw() {
    begin();
    state_ = sim::EndState::DRAW;
}

// The menu's quit over a network: phase 3.
void RoundEnd::quit_online() {
    state_ = sim::EndState::QUIT;
    phase_ = EnginePhase::LEAVING;
}

bool RoundEnd::engine_steps() const { return state_ != sim::EndState::QUIT && state_ != sim::EndState::DRAW; }

}  // namespace wh::match_engine
