// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/match_sound_load.hh>

#include <wh/match_setup/team_speech.hh>
#include <wh/sound/sound_rate.hh>

#include <spdlog/spdlog.h>

#include <string_view>
#include <utility>

namespace wh::game {

std::shared_ptr<sound::MatchSound> load_match_sound(const sim::setup::MatchRequest& request,
                                                    const filesystem::GameFolder& folder,
                                                    const assets::LoadStep& step) {
    const match_setup::SpeechPlaces places = match_setup::speech_places(request, folder);
    // The music reads its next tracks as the match goes on.
    auto sound = sound::MatchSound::load([folder](std::string_view path) { return folder.read(path); }, places.teams,
                                         places.common, sound::SOUND_RATE, {}, step);
    if (!sound) {
        spdlog::warn("the match plays without sound: {}", sound.error());
        return nullptr;
    }

    return *std::move(sound);
}

}  // namespace wh::game
