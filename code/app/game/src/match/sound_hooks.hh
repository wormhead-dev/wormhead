// SPDX-License-Identifier: GPL-3.0-or-later
// What a match's engine tells the match's sound, after what its hooks tell
// the rest: each step's end plays the step's sounds, the instant replay's
// reload stops those of the objects it took away, and each display tick of
// the fast replay plays the ambience the match asks for. And what the
// frame's keys tell it: Space in the instant replay stops the sounds of its
// slow motion that no object keeps, and the chat line clicks as it is typed
// in. And the weapon panel clicks as it is used.
#pragma once

#include <wh/controls/engine/local_action.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/match_engine/engine_options.hh>

#include <span>

namespace wh::sound {
class MatchSound;
}  // namespace wh::sound

namespace wh::game {

// `options` tell `sound` too. It is read as each hook is called: none, as once
// the match has ended, is told nothing.
void tell_sound(match_engine::EngineOptions& options, sound::MatchSound* const& sound);

// The sound's part of the frame's `actions`, if there is a sound.
void hear_keys(std::span<const controls::LocalAction> actions, sound::MatchSound* sound);

// The panel's `cues` played, if there is a sound.
void hear_panel(std::span<const controls::PanelCue> cues, sound::MatchSound* sound);

}  // namespace wh::game
