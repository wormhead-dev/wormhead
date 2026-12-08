// SPDX-License-Identifier: GPL-3.0-or-later
// A match's sound as it is set up: its effects, its teams' speech and its
// music from the game's files.
#pragma once

#include <wh/assets/load_step.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sound/match_sound.hh>

#include <memory>

namespace wh::game {

// The sound of the match `request` sets up, from the game's files in
// `folder`: its teams' banks where `request` has them, its music not
// started (sound::MatchSound::start_music). `step` hears the steps of the
// loading WA.exe's loading screen counts. None, with a warning, when the
// banks are named past what WA holds.
[[nodiscard]] std::shared_ptr<sound::MatchSound> load_match_sound(const sim::setup::MatchRequest& request,
                                                                  const filesystem::GameFolder& folder,
                                                                  const assets::LoadStep& step = {});

}  // namespace wh::game
