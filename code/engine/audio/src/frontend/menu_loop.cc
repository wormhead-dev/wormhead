// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/frontend/menu_loop.hh>

#include <wh/audio/frontend/previews.hh>
#include <wh/audio/mixer/levels.hh>

namespace wh::audio::frontend {

MenuLoop::MenuLoop(VoiceSink& sink, SampleId sample, std::uint32_t rate) : sink_(&sink), sample_(sample), rate_(rate) {}

void MenuLoop::play(std::int32_t volume_percent) {
    volume_percent_ = volume_percent;
    // One DirectSound buffer: playing it again starts it over.
    stop();
    voice_ = sink_->start({.sample = sample_, .loop = true, .rate = rate_, .level = heard_level(), .pan = 0});
}

void MenuLoop::stop() {
    if (voice_ != NO_VOICE) {
        sink_->stop(voice_);
        voice_ = NO_VOICE;
    }
}

void MenuLoop::set_volume(std::int32_t volume_percent) {
    volume_percent_ = volume_percent;

    if (voice_ != NO_VOICE) {
        sink_->set_level(voice_, heard_level());
    }
}

void MenuLoop::set_focused(bool focused) {
    if (focused == focused_) {
        return;
    }

    focused_ = focused;

    if (voice_ != NO_VOICE) {
        sink_->set_level(voice_, heard_level());
    }
}

std::int32_t MenuLoop::heard_level() const { return focused_ ? frontend_level(volume_percent_) : SILENT_MILLIBELS; }

}  // namespace wh::audio::frontend
