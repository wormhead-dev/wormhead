// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/sound_hooks.hh>

#include <wh/audio/classic/classic_director.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sound/match_sound.hh>

#include <cstdint>
#include <span>
#include <utility>
#include <variant>

namespace wh::game {

namespace {

// The panel's and the chat line's sounds play at once on priority 8.
constexpr std::int32_t SCREEN_SOUND_PRIORITY = 8;

}  // namespace

void tell_sound(match_engine::EngineOptions& options, sound::MatchSound* const& sound) {
    options.after_step = [then = std::move(options.after_step), &sound](const sim::MatchState& state,
                                                                        const match_engine::TakenStep& step) {
        if (then) {
            then(state, step);
        }

        if (sound != nullptr) {
            sound->end_step(state);
        }
    };
    options.after_reload = [then = std::move(options.after_reload), &sound](const sim::MatchState& state) {
        if (then) {
            then(state);
        }

        if (sound != nullptr) {
            sound->reload();
        }
    };
    options.display_tick = [then = std::move(options.display_tick), &sound](const sim::MatchState& state) {
        if (then) {
            then(state);
        }

        if (sound != nullptr) {
            sound->presentation(state);
        }
    };
}

void hear_keys(std::span<const controls::LocalAction> actions, sound::MatchSound* sound) {
    if (sound == nullptr) {
        return;
    }

    for (const controls::LocalAction& action : actions) {
        if (std::holds_alternative<controls::EndReplaySlowdown>(action)) {
            sound->end_replay_slowdown();
        }

        // The chat line's key taken or character lost, at full volume, and the
        // line refused.
        if (const auto* typed = std::get_if<controls::ChatSound>(&action)) {
            sound->play_one_shot({.effect = typed->cue == controls::ChatCue::TYPED ? ids::EffectSample::KEY_CLICK
                                                                                   : ids::EffectSample::KEY_ERASE,
                                  .full_volume = true,
                                  .priority = SCREEN_SOUND_PRIORITY,
                                  .volume = audio::classic::UNIT_VOLUME});
        } else if (std::holds_alternative<controls::ChatRefused>(action)) {
            sound->play_one_shot({.effect = ids::EffectSample::WARNING_BEEP,
                                  .full_volume = false,
                                  .priority = SCREEN_SOUND_PRIORITY,
                                  .volume = audio::classic::UNIT_VOLUME});
        }
    }
}

void hear_panel(std::span<const controls::PanelCue> cues, sound::MatchSound* sound) {
    if (sound == nullptr) {
        return;
    }

    // The panel's clicks play at once, as WA's do, whatever the silence gate.
    for (const controls::PanelCue cue : cues) {
        if (cue != controls::PanelCue::NONE) {
            sound->play_one_shot({.effect = cue == controls::PanelCue::TAKEN ? ids::EffectSample::CURSOR_SELECT
                                                                             : ids::EffectSample::WARNING_BEEP,
                                  .full_volume = false,
                                  .priority = SCREEN_SOUND_PRIORITY,
                                  .volume = audio::classic::UNIT_VOLUME});
        }
    }
}

}  // namespace wh::game
